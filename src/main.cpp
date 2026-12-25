#include <mysql.h>

#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>

#include "mysql.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace mysqlcomponent {

namespace {

constexpr size_t LoggedQuery = 512;
constexpr size_t PushedQuery = 1024;

// The machine of SA-MP takes values larger than the free memory, so they are measured here first.
constexpr size_t SpareCells = 16;

double milliseconds(Clock::duration duration) {
	return std::chrono::duration<double, std::milli>(duration).count();
}

std::string clip(const std::string& query, size_t length) {
	std::string text = query.substr(0, length);
	for (char& character : text) {
		if (character == '\n' || character == '\r' || character == '\t') {
			character = ' ';
		}
	}
	if (query.size() > length) {
		text.append("...");
	}
	return text;
}

int arguments(const cell* params) {
	return int(params[0] / sizeof(cell));
}

const char* runTimeError(int error) {
	switch (error) {
		case AMX_ERR_ASSERT:
			return "assertion failed";
		case AMX_ERR_STACKERR:
			return "the stack met the heap, which #pragma dynamic keeps apart";
		case AMX_ERR_BOUNDS:
			return "array index out of bounds";
		case AMX_ERR_MEMACCESS:
			return "invalid memory access";
		case AMX_ERR_NATIVE:
			return "a native failed";
		case AMX_ERR_DIVIDE:
			return "divide by zero";
		default:
			return "the script gave up";
	}
}

bool owns(AMX* amx, size_t slot) {
	const std::vector<AMX*>& owners = state().owners[slot];
	return std::find(owners.begin(), owners.end(), amx) != owners.end();
}

size_t freeCells(AMX* amx) {
	return size_t(std::max<cell>(amx->stk - amx->hea, 0)) / sizeof(cell);
}

class PublicCall {
public:
	explicit PublicCall(AMX* amx)
		: amx_(amx)
		, heap_(amx->hea)
		, stack_(amx->stk) {
	}

	void push(cell value) {
		if (error_ == AMX_ERR_NONE) {
			error_ = amx::Push(amx_, value);
		}
	}

	void push(const std::string& text) {
		cell ignored = 0;
		if (fits(text.size() + 1)) {
			error_ = amx::PushString(amx_, &ignored, nullptr, text.c_str(), 0, 0);
		}
	}

	void push(const std::vector<cell>& array) {
		cell ignored = 0;
		if (fits(array.size())) {
			error_ = amx::PushArray(amx_, &ignored, nullptr, array.data(), int(array.size()));
		}
	}

	void run(int index, const std::string& name) {
		if (error_ != AMX_ERR_NONE) {
			amx_->stk = stack_;
			amx_->paramcount = 0;
			amx::Release(amx_, heap_);
			log(LogError, "[MySQL] %s was not called: its values need more memory than the script has left, which #pragma dynamic gives.", name.c_str());
			return;
		}
		cell ignored = 0;
		int error = amx::Exec(amx_, &ignored, index);
		amx::Release(amx_, heap_);
		if (error != AMX_ERR_NONE && error != AMX_ERR_SLEEP) {
			log(LogError, "[MySQL] %s stopped with run time error %d: %s.", name.c_str(), error, runTimeError(error));
		}
	}

private:
	bool fits(size_t cells) {
		if (error_ == AMX_ERR_NONE && cells + SpareCells > freeCells(amx_)) {
			error_ = AMX_ERR_MEMORY;
		}
		return error_ == AMX_ERR_NONE;
	}

	AMX* amx_;
	cell heap_;
	cell stack_;
	int error_ = AMX_ERR_NONE;
};

}

State& state() {
	static State instance;
	return instance;
}

std::string Settings::identity() const {
	return host + '\n' + std::to_string(port) + '\n' + user + '\n' + password + '\n' + database;
}

Script* scriptOf(AMX* amx) {
	State& s = state();
	if (amx == s.lastAmx && s.lastScript != nullptr) {
		return s.lastScript;
	}
	auto found = s.scripts.find(amx);
	if (found == s.scripts.end()) {
		return nullptr;
	}
	s.lastAmx = amx;
	s.lastScript = &found->second;
	return s.lastScript;
}

void loadScript(AMX* amx) {
	State& s = state();
	registerNatives(amx);
	Script& entry = s.scripts[amx];
	entry = Script();
	entry.amx = amx;
	entry.serial = ++s.serial;
	s.lastAmx = nullptr;
	s.lastScript = nullptr;
}

bool findPublic(AMX* amx, const char* name, int& index) {
	if (amx::FindPublic(amx, name, &index) != AMX_ERR_NONE || index < 0) {
		return false;
	}
	char found[128] = {};
	return amx::GetPublic(amx, index, found) == AMX_ERR_NONE && std::strcmp(found, name) == 0;
}

Connection* connectionOf(cell handle) {
	State& s = state();
	if (handle < 1 || handle > cell(s.connections.size())) {
		return nullptr;
	}
	return s.connections[size_t(handle) - 1].get();
}

Result* currentResult(AMX* amx) {
	Script* script = scriptOf(amx);
	return script == nullptr ? nullptr : script->readings.back().active().get();
}

ResultSet* currentSet(AMX* amx) {
	Result* result = currentResult(amx);
	if (result == nullptr || result->set >= result->sets.size()) {
		return nullptr;
	}
	return &result->sets[result->set];
}

int saveCache(Script& script, const std::shared_ptr<Result>& result) {
	int id = script.nextCache++;
	script.caches.emplace(id, result);
	if (script.caches.size() == script.manyCaches) {
		log(LogWarning, "[MySQL] A script holds %d saved caches, the last one of \"%s\". Each keeps its rows in memory until cache_delete.", int(script.manyCaches), clip(result->query, LoggedQuery).c_str());
		script.manyCaches *= 2;
	}
	return id;
}

void log(int level, const char* format, ...) {
	State& s = state();
	if ((s.logLevel & level) == 0) {
		return;
	}
	char text[2048];
	va_list arguments;
	va_start(arguments, format);
	std::vsnprintf(text, sizeof text, format, arguments);
	va_end(arguments);
	if (s.core != nullptr) {
		if (level == LogError) {
			s.core->logLn(LogLevel::Error, "%s", text);
		} else if (level == LogWarning) {
			s.core->logLn(LogLevel::Warning, "%s", text);
		} else {
			s.core->printLn("%s", text);
		}
	} else if (s.logprintf != nullptr) {
		s.logprintf("%s", text);
	}
}

int openConnection(AMX* amx, Settings settings) {
	State& s = state();
	if (!s.duplicateConnections) {
		std::string identity = settings.identity();
		for (size_t slot = 0; slot != s.connections.size(); ++slot) {
			if (s.connections[slot] && s.connections[slot]->settings().identity() == identity) {
				if (s.duplicateWarning) {
					log(LogWarning, "[MySQL] A connection to %s:%u as %s, database %s, is open already, so its handle %d is given again.", settings.host.c_str(), settings.port, settings.user.c_str(), settings.database.c_str(), int(slot) + 1);
				}
				if (!owns(amx, slot)) {
					s.owners[slot].push_back(amx);
				}
				return int(slot) + 1;
			}
		}
	}
	size_t slot = 0;
	while (slot != s.connections.size() && s.connections[slot]) {
		++slot;
	}
	if (slot == s.connections.size()) {
		s.connections.emplace_back();
		s.owners.emplace_back();
	}
	int id = int(slot) + 1;
	auto connection = std::make_unique<Connection>(id, std::move(settings));
	connection->start();
	auto job = std::make_unique<Job>();
	job->kind = JobKind::Connect;
	job->connection = id;
	job->amx = amx;
	job = connection->run(std::move(job));
	const Settings& used = connection->settings();
	const Result& result = *job->result;
	connection->errorNumber = result.error;
	connection->errorMessage = result.message;
	if (result.error == 0) {
		log(LogInfo, "[MySQL] Connected to %s:%u as %s, database %s, %s, character set %s, %s.", used.host.c_str(), used.port, used.user.c_str(), used.database.empty() ? "none" : used.database.c_str(), result.server.c_str(), used.charset.c_str(), result.tls.empty() ? "without TLS" : result.tls.c_str());
	} else {
		log(LogError, "[MySQL] Cannot connect to %s:%u as %s: error %d, %s. Queries will try again.", used.host.c_str(), used.port, used.user.c_str(), result.error, result.message.c_str());
	}
	s.connections[slot] = std::move(connection);
	s.owners[slot] = { amx };
	return id;
}

void report(Connection& connection, Job& job) {
	Result& result = *job.result;
	++connection.done;
	connection.totalTime += result.time;
	connection.longest = std::max(connection.longest, result.time);
	if (job.kind == JobKind::Connect) {
		return;
	}
	if (result.error != 0) {
		++connection.failed;
		if (job.batch) {
			log(LogError, "[MySQL] Error %d (%s) in a batch of %u row%s of \"%s\": %s", result.error, result.sqlstate.c_str(), unsigned(job.rows->count), job.rows->count == 1 ? "" : "s", clip(result.query, LoggedQuery).c_str(), result.message.c_str());
		} else {
			log(LogError, "[MySQL] Error %d (%s) in \"%s\": %s", result.error, result.sqlstate.c_str(), clip(result.query, LoggedQuery).c_str(), result.message.c_str());
		}
	}
	if (connection.settings().slowQuery > 0.0 && result.time >= connection.settings().slowQuery) {
		log(LogWarning, "[MySQL] Slow query, %.1f ms after %.1f ms in the queue: %s", result.time, result.wait, clip(result.query, LoggedQuery).c_str());
	}
	log(LogDebug, "[MySQL] %.3f ms after %.3f ms in the queue on handle %d: %s", result.time, result.wait, connection.id(), clip(result.query, LoggedQuery).c_str());
}

void reportRefusal(Connection& connection, const std::string& reason) {
	++connection.refused;
	Clock::time_point now = Clock::now();
	if (now - connection.refusalLogged < std::chrono::seconds(1)) {
		++connection.refusalsUnlogged;
		return;
	}
	if (connection.refusalsUnlogged != 0) {
		log(LogWarning, "[MySQL] A query was refused: %s. %llu more were refused since the line before.", reason.c_str(), (unsigned long long)connection.refusalsUnlogged);
	} else {
		log(LogWarning, "[MySQL] A query was refused: %s.", reason.c_str());
	}
	connection.refusalLogged = now;
	connection.refusalsUnlogged = 0;
}

void callError(Script& script, int connection, const Result& result, const std::string& callback) {
	int index = -1;
	if (!findPublic(script.amx, "OnQueryError", index)) {
		return;
	}
	AMX* amx = script.amx;
	PublicCall call(amx);
	call.push(connection);
	call.push(clip(result.query, std::min(PushedQuery, freeCells(amx) / 2)));
	call.push(callback);
	call.push(result.message);
	call.push(result.error);
	call.run(index, "OnQueryError");
}

bool captureCallback(AMX* amx, const cell* params, int name, int format, int first, Callback& callback, int& next, std::string& error) {
	callback = Callback();
	next = first;
	int count = arguments(params);
	if (name != 0 && count >= name && !readString(amx, params[name], callback.name)) {
		error = "the name of the callback cannot be read";
		return false;
	}
	std::string letters;
	if (format != 0 && count >= format && !readString(amx, params[format], letters)) {
		error = "the format of the callback cannot be read";
		return false;
	}
	if (!callback.name.empty() && !findPublic(amx, callback.name.c_str(), callback.index)) {
		error = "the callback " + callback.name + " is not a public of the script";
		return false;
	}
	cell* array = nullptr;
	cell arrayRoom = 0;
	for (char letter : letters) {
		if (array != nullptr && letter != 'd' && letter != 'i') {
			error = std::string("the format of the callback has '") + letter + "' after 'a', where the size of the array goes, as 'd' or 'i'";
			return false;
		}
		if (next > count) {
			error = "the format of the callback has more letters than values";
			return false;
		}
		cell address = params[next++];
		CallbackArgument argument;
		switch (letter) {
			case 'd':
			case 'i':
			case 'f':
			case 'b': {
				cell* value = addressOf(amx, address);
				if (value == nullptr) {
					error = "a value of the callback cannot be read";
					return false;
				}
				if (array != nullptr) {
					if (*value <= 0 || *value > arrayRoom) {
						error = "the size " + std::to_string(*value) + " given for an array of the callback is not valid";
						return false;
					}
					CallbackArgument copied;
					copied.kind = 'a';
					copied.array.assign(array, array + *value);
					callback.arguments.push_back(std::move(copied));
					array = nullptr;
				}
				argument.value = *value;
				break;
			}
			case 's':
				argument.kind = 's';
				if (!readString(amx, address, argument.text)) {
					error = "a string of the callback cannot be read";
					return false;
				}
				break;
			case 'a':
				array = addressOf(amx, address);
				arrayRoom = cell(roomOf(amx, address));
				if (array == nullptr) {
					error = "an array of the callback cannot be read";
					return false;
				}
				continue;
			case 'r':
				argument.kind = 'r';
				argument.value = address;
				break;
			default:
				error = std::string("the format of the callback has the letter '") + letter + "', which is none of d, i, f, b, s, a and r";
				return false;
		}
		callback.arguments.push_back(std::move(argument));
	}
	if (array != nullptr) {
		error = "the format of the callback ends with 'a', with no size after it";
		return false;
	}
	return true;
}

void callPublic(Script& script, const Callback& callback, const std::string* lastText, const cell* lastValue) {
	PublicCall call(script.amx);
	if (lastText != nullptr) {
		call.push(*lastText);
	} else if (lastValue != nullptr) {
		call.push(*lastValue);
	}
	for (auto argument = callback.arguments.rbegin(); argument != callback.arguments.rend(); ++argument) {
		switch (argument->kind) {
			case 's':
				call.push(argument->text);
				break;
			case 'a':
				call.push(argument->array);
				break;
			default:
				call.push(argument->value);
				break;
		}
	}
	call.run(callback.index, callback.name);
}

bool closeConnection(int id) {
	State& s = state();
	if (id < 1 || id > int(s.connections.size()) || !s.connections[size_t(id) - 1]) {
		return false;
	}
	std::unique_ptr<Connection> connection = std::move(s.connections[size_t(id) - 1]);
	s.owners[size_t(id) - 1].clear();
	connection->stop();
	std::vector<std::unique_ptr<Job>> jobs;
	connection->collect(jobs);
	for (std::unique_ptr<Job>& job : jobs) {
		if (job->kind == JobKind::CloseStatement) {
			continue;
		}
		job->result->time = milliseconds(job->ended - job->started);
		job->result->wait = milliseconds(job->started - job->queued);
		report(*connection, *job);
	}
	return true;
}

bool leaveConnection(AMX* amx, int id) {
	if (connectionOf(id) != nullptr && owns(amx, size_t(id) - 1)) {
		std::vector<AMX*>& owners = state().owners[size_t(id) - 1];
		owners.erase(std::find(owners.begin(), owners.end(), amx));
		if (!owners.empty()) {
			return true;
		}
	}
	return closeConnection(id);
}

void dispatch(std::vector<std::unique_ptr<Job>>& jobs) {
	for (std::unique_ptr<Job>& job : jobs) {
		if (job->kind == JobKind::CloseStatement) {
			continue;
		}
		Result& result = *job->result;
		result.wait = milliseconds(job->started - job->queued);
		result.time = milliseconds(job->ended - job->started);
		Connection* connection = connectionOf(job->connection);
		if (connection == nullptr) {
			continue;
		}
		report(*connection, *job);
		Script* script = scriptOf(job->amx);
		if (script == nullptr || script->serial != job->owner) {
			continue;
		}
		connection->errorNumber = result.error;
		connection->errorMessage = result.message;
		if (result.error != 0) {
			bool calledAnyway = connection->settings().errorCallback && job->kind != JobKind::Prepare;
			callError(*script, job->connection, result, job->callback.name);
			script = scriptOf(job->amx);
			if (!calledAnyway || script == nullptr) {
				continue;
			}
		} else if (job->orm != 0) {
			applyOrm(*script, *job);
		}
		if (job->callback.empty()) {
			continue;
		}
		script->readings.push_back({ job->result, {} });
		callPublic(*script, job->callback, nullptr, nullptr);
		script = scriptOf(job->amx);
		if (script != nullptr && script->readings.size() > 1) {
			script->readings.pop_back();
		}
	}
}

void forgetScript(AMX* amx) {
	State& s = state();
	for (size_t slot = 0; slot != s.connections.size(); ++slot) {
		if (owns(amx, slot)) {
			leaveConnection(amx, int(slot) + 1);
		}
	}
	auto script = s.scripts.find(amx);
	if (script != s.scripts.end()) {
		for (auto& entry : script->second.statements) {
			Connection* connection = connectionOf(entry.second.connection);
			if (connection == nullptr) {
				continue;
			}
			auto job = std::make_unique<Job>();
			job->kind = JobKind::CloseStatement;
			job->statement = entry.second.key;
			job->connection = connection->id();
			connection->submit(std::move(job));
		}
	}
	s.scripts.erase(amx);
	s.lastAmx = nullptr;
	s.lastScript = nullptr;
}

void closeAll() {
	State& s = state();
	for (size_t slot = 0; slot != s.connections.size(); ++slot) {
		if (s.connections[slot]) {
			closeConnection(int(slot) + 1);
		}
	}
}

void tick() {
	State& s = state();
	std::vector<std::unique_ptr<Job>> jobs;
	for (std::unique_ptr<Connection>& connection : s.connections) {
		if (connection) {
			connection->collect(jobs);
		}
	}
	if (!jobs.empty()) {
		dispatch(jobs);
	}
	std::vector<std::unique_ptr<PasswordJob>> passwords;
	s.passwords.collect(passwords);
	if (!passwords.empty()) {
		dispatchPasswords(passwords);
	}
}

void shutdown() {
	State& s = state();
	s.passwords.stop();
	closeAll();
	s.scripts.clear();
	s.lastAmx = nullptr;
	s.lastScript = nullptr;
	mysql_library_end();
}

}

using namespace mysqlcomponent;

class MySQLComponent final : public IComponent, public PawnEventHandler, public CoreEventHandler {
public:
	PROVIDE_UID(0xe55ced8c47fd2d9b);

	StringView componentName() const override {
		return "mysql";
	}

	SemanticVersion componentVersion() const override {
		return SemanticVersion(COMPONENT_VERSION_MAJOR, COMPONENT_VERSION_MINOR, COMPONENT_VERSION_PATCH, 0);
	}

	void onLoad(ICore* core) override {
		State& s = state();
		s.core = core;
		mysql_library_init(0, nullptr, nullptr);
		core->getEventDispatcher().addEventHandler(this);
		core->printLn("mysql " COMPONENT_VERSION " with MariaDB Connector/C %s.", mysql_get_client_info());
	}

	void onInit(IComponentList* components) override {
		State& s = state();
		s.pawn = components->queryComponent<IPawnComponent>();
		if (s.pawn != nullptr) {
			amx::use(s.pawn->getAmxFunctions().data());
			s.pawn->getEventDispatcher().addEventHandler(this);
		}
	}

	void onAmxLoad(IPawnScript& script) override {
		loadScript(script.GetAMX());
	}

	void onAmxUnload(IPawnScript& script) override {
		forgetScript(script.GetAMX());
	}

	void onTick(Microseconds elapsed, TimePoint now) override {
		tick();
	}

	void onFree(IComponent* component) override {
		State& s = state();
		if (component == s.pawn && s.pawn != nullptr) {
			s.pawn->getEventDispatcher().removeEventHandler(this);
			s.pawn = nullptr;
		}
	}

	void reset() override {
	}

	void free() override {
		State& s = state();
		if (s.core != nullptr) {
			s.core->getEventDispatcher().removeEventHandler(this);
		}
		if (s.pawn != nullptr) {
			s.pawn->getEventDispatcher().removeEventHandler(this);
			s.pawn = nullptr;
		}
		shutdown();
		s.core = nullptr;
		delete this;
	}
};

COMPONENT_ENTRY_POINT() {
	return new MySQLComponent();
}

#if defined _WIN32
#define PLUGIN_CALL __stdcall
#define PLUGIN_EXPORT extern "C"
#else
#define PLUGIN_CALL
#define PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

constexpr unsigned PluginVersion = 0x0200;
constexpr unsigned PluginNatives = 0x10000;
constexpr unsigned PluginTick = 0x20000;
constexpr int PluginLog = 0x00;
constexpr int PluginAmxExports = 0x10;

}

PLUGIN_EXPORT unsigned int PLUGIN_CALL Supports() {
	return PluginVersion | PluginNatives | PluginTick;
}

PLUGIN_EXPORT bool PLUGIN_CALL Load(void** data) {
	State& s = state();
	amx::use(static_cast<void* const*>(data[PluginAmxExports]));
	s.logprintf = reinterpret_cast<void (*)(const char*, ...)>(data[PluginLog]);
	mysql_library_init(0, nullptr, nullptr);
	s.logprintf("  mysql " COMPONENT_VERSION " with MariaDB Connector/C %s.", mysql_get_client_info());
	return true;
}

PLUGIN_EXPORT void PLUGIN_CALL Unload() {
	shutdown();
	state().logprintf = nullptr;
}

PLUGIN_EXPORT int PLUGIN_CALL AmxLoad(AMX* amx) {
	loadScript(amx);
	return AMX_ERR_NONE;
}

PLUGIN_EXPORT int PLUGIN_CALL AmxUnload(AMX* amx) {
	forgetScript(amx);
	return AMX_ERR_NONE;
}

PLUGIN_EXPORT void PLUGIN_CALL ProcessTick() {
	tick();
}
