#include "mysql.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace mysqlcomponent {

namespace {

enum JsonType : cell {
	JsonNone,
	JsonNull,
	JsonBool,
	JsonInt,
	JsonFloat,
	JsonString,
	JsonArray,
	JsonObject
};

enum OrmError : cell {
	OrmInvalid,
	OrmOk,
	OrmNoData
};

constexpr cell InvalidFieldType = -1;

struct Option {
	const char* key;
	char kind;
};

constexpr Option Options[] = {
	{ "auto_reconnect", 'b' },
	{ "multi_statements", 'b' },
	{ "pool_size", 'i' },
	{ "server_port", 'i' },
	{ "ssl_enable", 'b' },
	{ "ssl_key_file", 's' },
	{ "ssl_cert_file", 's' },
	{ "ssl_ca_file", 's' },
	{ "ssl_ca_path", 's' },
	{ "ssl_cipher", 's' },
	{ "ssl_verify", 'b' },
	{ "ssl_crl_file", 's' },
	{ "ssl_crl_path", 's' },
	{ "tls_version", 's' },
	{ "ssl_fingerprint", 's' },
	{ "charset", 's' },
	{ "connect_timeout", 'i' },
	{ "read_timeout", 'i' },
	{ "write_timeout", 'i' },
	{ "slow_query", 'i' },
	{ "max_query_length", 'i' },
	{ "max_pending", 'i' },
	{ "max_queries_per_second", 'i' },
	{ "error_callback", 'b' }
};

cell optional(const cell* params, int index, cell fallback) {
	return params[0] >= cell(index * sizeof(cell)) ? params[index] : fallback;
}

int arguments(const cell* params) {
	return int(params[0] / sizeof(cell));
}

bool writeCell(AMX* amx, cell address, cell value) {
	cell* target = addressOf(amx, address);
	if (target == nullptr) {
		return false;
	}
	*target = value;
	return true;
}

bool readCell(AMX* amx, cell address, cell& value) {
	cell* source = addressOf(amx, address);
	if (source == nullptr) {
		return false;
	}
	value = *source;
	return true;
}

long long toInteger(const char* text, uint32_t length) {
	long long value = 0;
	auto read = std::from_chars(text, text + length, value);
	if (read.ec == std::errc() && read.ptr == text + length) {
		return value;
	}
	return (long long)std::strtod(text, nullptr);
}

float toFloat(const char* text, uint32_t length) {
	float value = 0.0f;
	auto read = std::from_chars(text, text + length, value);
	return read.ec == std::errc() ? value : float(std::strtod(text, nullptr));
}

bool toBool(const char* text, uint32_t length) {
	if (length == 4 && (std::memcmp(text, "true", 4) == 0 || std::memcmp(text, "TRUE", 4) == 0)) {
		return true;
	}
	return toInteger(text, length) != 0;
}

std::string lower(std::string text) {
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return text;
}

void warn(const char* native, const std::string& message) {
	log(LogWarning, "[MySQL] %s: %s.", native, message.c_str());
}

int columnByName(AMX* amx, ResultSet& set, cell address) {
	static std::string name;
	if (!readString(amx, address, name)) {
		return -1;
	}
	int column = set.find(name);
	if (column < 0) {
		Script* script = scriptOf(amx);
		if (script != nullptr && script->missing.insert(name).second) {
			log(LogWarning, "[MySQL] The result has no field %s.", name.c_str());
		}
	}
	return column;
}

bool cellAt(AMX* amx, cell row, int column, const char*& text, uint32_t& length) {
	ResultSet* set = currentSet(amx);
	return set != nullptr && row >= 0 && column >= 0 && set->cell(uint32_t(row), uint32_t(column), text, length);
}

bool cellByName(AMX* amx, cell row, cell field, const char*& text, uint32_t& length) {
	ResultSet* set = currentSet(amx);
	if (set == nullptr || row < 0) {
		return false;
	}
	int column = columnByName(amx, *set, field);
	return column >= 0 && set->cell(uint32_t(row), uint32_t(column), text, length);
}

cell writeText(AMX* amx, const char* text, uint32_t length, cell address, cell size) {
	return writeString(amx, address, text == nullptr ? std::string_view("NULL") : std::string_view(text, length), size) >= 0;
}

cell writeInteger(AMX* amx, const char* text, uint32_t length, cell address) {
	return text != nullptr && writeCell(amx, address, cell(toInteger(text, length)));
}

cell writeFloat(AMX* amx, const char* text, uint32_t length, cell address) {
	if (text == nullptr) {
		return false;
	}
	float value = toFloat(text, length);
	return writeCell(amx, address, amx_ftoc(value));
}

cell writeBool(AMX* amx, const char* text, uint32_t length, cell address) {
	return text != nullptr && writeCell(amx, address, toBool(text, length) ? 1 : 0);
}

bool submit(AMX* amx, Connection& connection, std::unique_ptr<Job> job) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return false;
	}
	size_t length = job->query.size() + (job->rows ? job->rows->bytes() : 0);
	for (const Step& step : job->steps) {
		length += step.query.size() + (step.rows ? step.rows->bytes() : 0);
	}
	std::string reason;
	if (!connection.admit(length, reason)) {
		reportRefusal(connection, reason);
		return false;
	}
	job->amx = amx;
	job->owner = script->serial;
	job->connection = connection.id();
	++connection.sent;
	connection.submit(std::move(job));
	return true;
}

std::unique_ptr<Job> queryJob(std::string query, Callback callback, bool parallel) {
	auto job = std::make_unique<Job>();
	job->query = std::move(query);
	job->callback = std::move(callback);
	job->parallel = parallel;
	return job;
}

cell runSync(AMX* amx, Connection& connection, std::unique_ptr<Job> job, bool useCache) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return 0;
	}
	size_t length = job->query.size() + (job->rows ? job->rows->bytes() : 0);
	for (const Step& step : job->steps) {
		length += step.query.size() + (step.rows ? step.rows->bytes() : 0);
	}
	std::string reason;
	if (!connection.admit(length, reason)) {
		reportRefusal(connection, reason);
		return 0;
	}
	job->amx = amx;
	job->owner = script->serial;
	job->connection = connection.id();
	++connection.sent;
	job = connection.run(std::move(job));
	Result& result = *job->result;
	result.wait = std::chrono::duration<double, std::milli>(job->started - job->queued).count();
	result.time = std::chrono::duration<double, std::milli>(job->ended - job->started).count();
	report(connection, *job);
	connection.errorNumber = result.error;
	connection.errorMessage = result.message;
	script = scriptOf(amx);
	if (script == nullptr) {
		return 0;
	}
	if (result.error != 0) {
		callError(*script, connection.id(), result, std::string());
		return 0;
	}
	if (!useCache) {
		return 0;
	}
	int id = script->nextCache++;
	script->caches[id] = job->result;
	setActive(*script, job->result, id);
	return id;
}

bool capture(AMX* amx, const cell* params, int name, int format, int first, Callback& callback, int& next, const char* native, bool exact = true) {
	std::string error;
	if (!captureCallback(amx, params, name, format, first, callback, next, error)) {
		warn(native, error);
		return false;
	}
	if (exact && next <= arguments(params)) {
		warn(native, "the callback is given more values than its format has letters");
		return false;
	}
	return true;
}

cell writeWhole(AMX* amx, cell address, std::string_view text, cell size, const char* native) {
	if (size <= 0 || text.size() >= size_t(size)) {
		warn(native, "the text takes " + std::to_string(text.size()) + " characters, more than the array holds");
		return false;
	}
	return writeString(amx, address, text, size) >= 0;
}

bool readFile(AMX* amx, cell address, std::vector<std::string>& queries, const char* native) {
	std::string name;
	if (!readString(amx, address, name)) {
		return false;
	}
	if (name.find("..") != std::string::npos) {
		warn(native, "the path " + name + " leaves scriptfiles");
		return false;
	}
	std::ifstream file(std::filesystem::path("scriptfiles") / name, std::ios::binary);
	if (!file) {
		warn(native, "cannot open scriptfiles/" + name);
		return false;
	}
	std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (!splitQueries(withoutMark(text), queries)) {
		warn(native, "scriptfiles/" + name + " ends inside a quote or a comment");
		return false;
	}
	if (queries.empty()) {
		warn(native, "scriptfiles/" + name + " has no query");
		return false;
	}
	return true;
}

std::unique_ptr<Job> stepsJob(const std::vector<std::string>& queries) {
	auto job = std::make_unique<Job>();
	job->kind = JobKind::Steps;
	for (const std::string& query : queries) {
		job->steps.push_back({ query, 0, nullptr });
	}
	job->query = queries.front();
	return job;
}

Builder* builderOf(AMX* amx, cell id) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return nullptr;
	}
	auto found = script->builders.find(int(id));
	return found == script->builders.end() ? nullptr : &found->second;
}

PreparedStatement* statementOf(AMX* amx, cell id) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return nullptr;
	}
	auto found = script->statements.find(int(id));
	return found == script->statements.end() ? nullptr : &found->second;
}

Batch* batchOf(AMX* amx, cell id) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return nullptr;
	}
	auto found = script->batches.find(int(id));
	return found == script->batches.end() ? nullptr : &found->second;
}

Transaction* transactionOf(AMX* amx, cell id) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return nullptr;
	}
	auto found = script->transactions.find(int(id));
	return found == script->transactions.end() ? nullptr : &found->second;
}

Orm* ormOf(AMX* amx, cell id) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return nullptr;
	}
	auto found = script->orms.find(int(id));
	return found == script->orms.end() ? nullptr : &found->second;
}

bool readRow(AMX* amx, const cell* params, int first, const std::string& kinds, Rows& rows, std::string& error) {
	static std::string text;
	size_t given = arguments(params) >= first ? size_t(arguments(params) - first + 1) : 0;
	if (given != kinds.size()) {
		error = "the statement takes " + std::to_string(kinds.size()) + " values, and " + std::to_string(given) + " were given";
		return false;
	}
	size_t textSize = rows.text.size();
	for (size_t index = 0; index != kinds.size(); ++index) {
		cell address = params[first + int(index)];
		bool read = true;
		switch (kinds[index]) {
			case 'i':
			case 'u':
			case 'f': {
				cell* value = addressOf(amx, address);
				if (value == nullptr) {
					read = false;
				} else if (kinds[index] == 'f') {
					rows.floats[index].push_back(amx_ctof(*value));
				} else {
					rows.integers[index].push_back(int32_t(*value));
				}
				break;
			}
			case 'Q': {
				cell* value = addressOf(amx, address);
				Builder* builder = value == nullptr ? nullptr : builderOf(amx, *value);
				if (builder == nullptr) {
					error = "%Q is not given a query being built";
					read = false;
				} else {
					rows.offsets[index].push_back(uint32_t(rows.text.size()));
					rows.lengths[index].push_back((unsigned long)builder->text.size());
					rows.text.append(builder->text);
				}
				break;
			}
			default:
				if (!readString(amx, address, text)) {
					read = false;
				} else {
					rows.offsets[index].push_back(uint32_t(rows.text.size()));
					rows.lengths[index].push_back((unsigned long)text.size());
					rows.text.append(text);
				}
				break;
		}
		if (read) {
			continue;
		}
		if (error.empty()) {
			error = "a value of the statement cannot be read";
		}
		for (size_t undo = 0; undo != index; ++undo) {
			if (kinds[undo] == 'i' || kinds[undo] == 'u') {
				rows.integers[undo].pop_back();
			} else if (kinds[undo] == 'f') {
				rows.floats[undo].pop_back();
			} else {
				rows.offsets[undo].pop_back();
				rows.lengths[undo].pop_back();
			}
		}
		rows.text.resize(textSize);
		return false;
	}
	++rows.count;
	return true;
}

std::unique_ptr<Job> statementJob(const PreparedStatement& prepared, std::unique_ptr<Rows> rows, bool batch) {
	auto job = std::make_unique<Job>();
	job->kind = JobKind::Statement;
	job->query = prepared.sql;
	job->statement = prepared.key;
	job->rows = std::move(rows);
	job->batch = batch;
	return job;
}

std::unique_ptr<Rows> statementRow(AMX* amx, const cell* params, int first, const PreparedStatement& prepared, const char* native) {
	auto rows = std::make_unique<Rows>();
	rows->init(prepared.types);
	std::string error;
	if (!readRow(amx, params, first, prepared.types, *rows, error)) {
		warn(native, error);
		return nullptr;
	}
	return rows;
}

yyjson_val* jsonValue(AMX* amx, cell row, cell field, cell key, bool* latin1 = nullptr) {
	ResultSet* set = currentSet(amx);
	if (set == nullptr || row < 0) {
		return nullptr;
	}
	int column = columnByName(amx, *set, field);
	if (column < 0) {
		return nullptr;
	}
	JsonCell* json = jsonOf(*set, uint32_t(row), uint32_t(column));
	if (json == nullptr) {
		return nullptr;
	}
	if (latin1 != nullptr) {
		*latin1 = set->latin1;
	}
	yyjson_val* root = yyjson_doc_get_root(json->doc);
	static std::string name;
	static std::string buffer;
	if (key == 0 || !readString(amx, key, name) || name.empty()) {
		return root;
	}
	std::string_view path = set->latin1 ? latin1ToUtf8(name, buffer) : std::string_view(name);
	if (path[0] == '/') {
		return yyjson_ptr_getn(root, path.data(), path.size());
	}
	return yyjson_obj_getn(root, path.data(), path.size());
}

int writeJsonText(AMX* amx, cell address, std::string_view text, cell size, bool latin1) {
	static std::string buffer;
	return writeString(amx, address, latin1 ? utf8ToLatin1(text, buffer) : text, size);
}

bool ormValue(AMX* amx, const OrmVariable& variable, bool backslash, std::string& output) {
	cell* value = addressOf(amx, variable.address);
	if (value == nullptr) {
		return false;
	}
	switch (variable.type) {
		case 'i':
			output.append(std::to_string(*value));
			return true;
		case 'f': {
			char buffer[64];
			float number = amx_ctof(*value);
			auto written = std::to_chars(buffer, buffer + sizeof buffer, std::isfinite(number) ? number : 0.0f);
			output.append(buffer, written.ptr);
			return true;
		}
		default: {
			std::string text;
			if (!readString(amx, variable.address, text)) {
				return false;
			}
			if (text.size() >= size_t(variable.size)) {
				text.resize(size_t(std::max<cell>(variable.size - 1, 0)));
			}
			appendEscaped(output, text, backslash);
			return true;
		}
	}
}

void ormWrite(AMX* amx, const OrmVariable& variable, const char* text, uint32_t length) {
	switch (variable.type) {
		case 'i':
			writeCell(amx, variable.address, text == nullptr ? 0 : cell(toInteger(text, length)));
			break;
		case 'f': {
			float value = text == nullptr ? 0.0f : toFloat(text, length);
			writeCell(amx, variable.address, amx_ftoc(value));
			break;
		}
		default:
			writeString(amx, variable.address, text == nullptr ? std::string_view() : std::string_view(text, length), variable.size);
			break;
	}
}

void ormRead(AMX* amx, const OrmVariable& variable, const ResultSet& set, uint32_t row) {
	int column = set.find(variable.name);
	const char* text = nullptr;
	uint32_t length = 0;
	if (column >= 0 && set.cell(row, uint32_t(column), text, length)) {
		ormWrite(amx, variable, text, length);
	}
}

void appendNames(const Orm& orm, std::string& query) {
	for (size_t index = 0; index != orm.variables.size(); ++index) {
		query.append(index == 0 ? "`" : ",`").append(orm.variables[index].name).push_back('`');
	}
}

bool ormQuery(AMX* amx, Orm& orm, OrmAction action, bool backslash, std::string& query, std::string& error) {
	if (orm.variables.empty() && action != OrmAction::Delete) {
		error = "the ORM has no variables";
		return false;
	}
	if (!orm.hasKey) {
		error = "the ORM has no key";
		return false;
	}
	std::string key;
	if (!ormValue(amx, orm.key, backslash, key)) {
		error = "the key of the ORM cannot be read";
		return false;
	}
	switch (action) {
		case OrmAction::Select:
			query = "SELECT ";
			appendNames(orm, query);
			query.append(" FROM `").append(orm.table).append("` WHERE `").append(orm.key.name).append("`='").append(key).append("' LIMIT 1");
			return true;
		case OrmAction::Update:
			query = "UPDATE `" + orm.table + "` SET ";
			for (size_t index = 0; index != orm.variables.size(); ++index) {
				query.append(index == 0 ? "`" : ",`").append(orm.variables[index].name).append("`='");
				if (!ormValue(amx, orm.variables[index], backslash, query)) {
					error = "the variable of " + orm.variables[index].name + " cannot be read";
					return false;
				}
				query.push_back('\'');
			}
			query.append(" WHERE `").append(orm.key.name).append("`='").append(key).append("' LIMIT 1");
			return true;
		case OrmAction::Insert:
			query = "INSERT INTO `" + orm.table + "` (";
			appendNames(orm, query);
			query.append(") VALUES (");
			for (size_t index = 0; index != orm.variables.size(); ++index) {
				query.append(index == 0 ? "'" : ",'");
				if (!ormValue(amx, orm.variables[index], backslash, query)) {
					error = "the variable of " + orm.variables[index].name + " cannot be read";
					return false;
				}
				query.push_back('\'');
			}
			query.push_back(')');
			return true;
		case OrmAction::Delete:
			query = "DELETE FROM `" + orm.table + "` WHERE `" + orm.key.name + "`='" + key + "' LIMIT 1";
			return true;
		default:
			return false;
	}
}

bool ormKeyIsSet(AMX* amx, const Orm& orm) {
	cell* value = addressOf(amx, orm.key.address);
	return value != nullptr && *value != 0;
}

cell ormSend(AMX* amx, const cell* params, OrmAction action, const char* native) {
	Orm* orm = ormOf(amx, params[1]);
	Connection* connection = orm == nullptr ? nullptr : connectionOf(orm->connection);
	if (connection == nullptr) {
		return false;
	}
	if (action == OrmAction::None) {
		action = orm->hasKey && ormKeyIsSet(amx, *orm) ? OrmAction::Update : OrmAction::Insert;
	}
	std::string query;
	std::string error;
	if (!ormQuery(amx, *orm, action, connection->backslashEscapes(), query, error)) {
		warn(native, error);
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 2, 3, 4, callback, next, native)) {
		return false;
	}
	auto job = queryJob(std::move(query), std::move(callback), false);
	job->orm = int(params[1]);
	job->action = action;
	return submit(amx, *connection, std::move(job));
}

cell ormAddVariable(AMX* amx, const cell* params, char type, cell size, int column, const char* native) {
	Orm* orm = ormOf(amx, params[1]);
	if (orm == nullptr) {
		return false;
	}
	OrmVariable variable;
	variable.type = type;
	variable.address = params[2];
	variable.size = size;
	if (!readString(amx, params[column], variable.name) || variable.name.empty()) {
		warn(native, "the column has no name");
		return false;
	}
	bool taken = orm->hasKey && orm->key.name == variable.name;
	for (const OrmVariable& existing : orm->variables) {
		taken = taken || existing.name == variable.name;
	}
	if (taken) {
		warn(native, "the ORM has a variable for " + variable.name + " already");
		return false;
	}
	orm->variables.push_back(std::move(variable));
	return true;
}

cell passwordWork(AMX* amx, const cell* params, std::unique_ptr<PasswordJob> job, int name, const char* native) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return false;
	}
	int next = 0;
	if (!capture(amx, params, name, name + 1, name + 2, job->callback, next, native)) {
		return false;
	}
	if (job->callback.empty()) {
		warn(native, "the hash is given only to a callback, and none was named");
		return false;
	}
	job->amx = amx;
	job->owner = script->serial;
	state().passwords.submit(std::move(job));
	return true;
}

/**
 * # Connections and options
 */

cell AMX_NATIVE_CALL n_mysql_connect(AMX* amx, const cell* params) {
	State& s = state();
	Settings settings;
	if (params[5] != 0) {
		auto found = s.options.find(int(params[5]));
		if (found == s.options.end()) {
			warn("mysql_connect", "the options " + std::to_string(params[5]) + " do not exist");
			return 0;
		}
		settings = found->second;
	}
	if (!readString(amx, params[1], settings.host) || !readString(amx, params[2], settings.user) || !readString(amx, params[3], settings.password) || !readString(amx, params[4], settings.database)) {
		return 0;
	}
	if (settings.host.empty() || settings.user.empty() || settings.database.empty()) {
		warn("mysql_connect", "the host, the user and the database cannot be empty");
		return 0;
	}
	return openConnection(amx, std::move(settings));
}

cell AMX_NATIVE_CALL n_mysql_connect_file(AMX* amx, const cell* params) {
	std::string path;
	if (arguments(params) >= 1 && !readString(amx, params[1], path)) {
		return 0;
	}
	if (path.empty()) {
		path = "mysql.ini";
	}
	std::error_code ignored;
	std::filesystem::path inScriptfiles = std::filesystem::path("scriptfiles") / path;
	if (std::filesystem::path(path).is_relative() && std::filesystem::is_regular_file(inScriptfiles, ignored)) {
		path = inScriptfiles.string();
	}
	Settings settings;
	std::string error;
	if (!readSettingsFile(path, settings, error)) {
		warn("mysql_connect_file", error);
		return 0;
	}
	return openConnection(amx, std::move(settings));
}

cell AMX_NATIVE_CALL n_mysql_close(AMX* amx, const cell* params) {
	return leaveConnection(amx, int(params[1]));
}

cell AMX_NATIVE_CALL n_mysql_unprocessed_queries(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	return connection == nullptr ? -1 : cell(connection->pending());
}

cell AMX_NATIVE_CALL n_mysql_global_options(AMX* amx, const cell* params) {
	State& s = state();
	switch (params[1]) {
		case 0:
			s.duplicateConnections = params[2] != 0;
			return true;
		case 1:
			s.duplicateWarning = params[2] != 0;
			return true;
		default:
			return false;
	}
}

cell AMX_NATIVE_CALL n_mysql_init_options(AMX* amx, const cell* params) {
	State& s = state();
	int id = s.nextOptions++;
	s.options[id] = Settings();
	return id;
}

cell AMX_NATIVE_CALL n_mysql_set_option(AMX* amx, const cell* params) {
	State& s = state();
	auto found = s.options.find(int(params[1]));
	cell type = params[2];
	if (found == s.options.end() || type < 0 || size_t(type) >= std::size(Options) || arguments(params) < 3) {
		return false;
	}
	const Option& option = Options[type];
	std::string value;
	if (option.kind == 's') {
		if (!readString(amx, params[3], value)) {
			return false;
		}
	} else {
		cell number = 0;
		if (!readCell(amx, params[3], number)) {
			return false;
		}
		value = option.kind == 'b' ? (number != 0 ? "true" : "false") : std::to_string(number);
	}
	Settings changed = found->second;
	std::string error;
	if (!setSetting(changed, option.key, value, error)) {
		warn("mysql_set_option", error);
		return false;
	}
	if (!safeCharset(changed.charset)) {
		warn("mysql_set_option", "the character set " + changed.charset + " cannot be escaped safely");
		return false;
	}
	found->second = std::move(changed);
	return true;
}

cell AMX_NATIVE_CALL n_mysql_log(AMX* amx, const cell* params) {
	state().logLevel = int(params[1]);
	return true;
}

cell AMX_NATIVE_CALL n_mysql_errno(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	return connection == nullptr ? -1 : connection->errorNumber;
}

cell AMX_NATIVE_CALL n_mysql_error(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[3]);
	if (connection == nullptr) {
		writeString(amx, params[1], "", params[2]);
		return false;
	}
	return writeString(amx, params[1], connection->errorMessage, params[2]) >= 0;
}

cell AMX_NATIVE_CALL n_mysql_escape_string(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[4]);
	std::string source;
	if (connection == nullptr || !connection->connected() || params[3] <= 0 || !readString(amx, params[1], source)) {
		return -1;
	}
	std::string escaped;
	appendEscaped(escaped, source, connection->backslashEscapes());
	if (escaped.size() >= size_t(params[3])) {
		warn("mysql_escape_string", "the escaped text takes " + std::to_string(escaped.size()) + " characters, more than the " + std::to_string(params[3] - 1) + " of the array");
		return -1;
	}
	return writeString(amx, params[2], escaped, params[3]);
}

cell AMX_NATIVE_CALL n_mysql_format(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	if (connection == nullptr || params[3] <= 0) {
		return 0;
	}
	Builder query;
	std::string error;
	if (!formatQuery(amx, params, 4, 5, connection->backslashEscapes(), query, error, false)) {
		warn("mysql_format", error);
		writeString(amx, params[2], "", params[3]);
		return 0;
	}
	if (query.text.size() >= size_t(params[3])) {
		warn("mysql_format", "the query takes " + std::to_string(query.text.size()) + " characters, more than the " + std::to_string(params[3] - 1) + " of the array");
		writeString(amx, params[2], "", params[3]);
		return 0;
	}
	return writeString(amx, params[2], query.text, params[3]);
}

cell AMX_NATIVE_CALL n_mysql_set_charset(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[2]);
	std::string charset;
	if (connection == nullptr || !readString(amx, params[1], charset)) {
		return false;
	}
	charset = lower(charset);
	if (!connection->connected() || !knownCharset(charset)) {
		return false;
	}
	if (!safeCharset(charset)) {
		warn("mysql_set_charset", "the character set " + charset + " cannot be escaped safely");
		return false;
	}
	connection->setCharset(charset);
	return true;
}

cell AMX_NATIVE_CALL n_mysql_get_charset(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[3]);
	if (connection == nullptr || !connection->connected()) {
		return false;
	}
	return writeWhole(amx, params[1], connection->charset(), params[2], "mysql_get_charset");
}

cell AMX_NATIVE_CALL n_mysql_stat(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[3]);
	if (connection == nullptr) {
		writeString(amx, params[1], "", params[2]);
		return false;
	}
	auto job = std::make_unique<Job>();
	job->kind = JobKind::Stat;
	job->amx = amx;
	job->connection = connection->id();
	job = connection->run(std::move(job));
	if (job->result->error != 0) {
		connection->errorNumber = job->result->error;
		connection->errorMessage = job->result->message;
		return false;
	}
	return writeWhole(amx, params[1], job->result->message, params[2], "mysql_stat");
}

cell AMX_NATIVE_CALL n_mysql_is_connected(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	return connection != nullptr && connection->connected();
}

cell AMX_NATIVE_CALL n_mysql_get_tls(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[3]);
	std::string tls = connection == nullptr ? std::string() : connection->tls();
	writeString(amx, params[1], tls, params[2]);
	return !tls.empty();
}

cell AMX_NATIVE_CALL n_mysql_stats(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[5]);
	if (connection == nullptr) {
		return false;
	}
	float average = connection->done == 0 ? 0.0f : float(connection->totalTime / double(connection->done));
	float longest = float(connection->longest);
	writeCell(amx, params[1], cell(connection->sent));
	writeCell(amx, params[2], cell(connection->failed));
	writeCell(amx, params[3], amx_ftoc(average));
	writeCell(amx, params[4], amx_ftoc(longest));
	return true;
}

/**
 * # Queries
 */

cell sendQuery(AMX* amx, const cell* params, bool parallel, const char* native) {
	Connection* connection = connectionOf(params[1]);
	std::string query;
	if (connection == nullptr || !readString(amx, params[2], query)) {
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 3, 4, 5, callback, next, native)) {
		return false;
	}
	return submit(amx, *connection, queryJob(std::move(query), std::move(callback), parallel));
}

cell sendFormatted(AMX* amx, const cell* params, bool parallel, const char* native) {
	Connection* connection = connectionOf(params[1]);
	if (connection == nullptr) {
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 3, 4, 5, callback, next, native, false)) {
		return false;
	}
	Builder query;
	std::string error;
	if (!formatQuery(amx, params, 2, next, connection->backslashEscapes(), query, error)) {
		warn(native, error);
		return false;
	}
	return submit(amx, *connection, queryJob(std::move(query.text), std::move(callback), parallel));
}

cell AMX_NATIVE_CALL n_mysql_tquery(AMX* amx, const cell* params) {
	return sendQuery(amx, params, false, "mysql_tquery");
}

cell AMX_NATIVE_CALL n_mysql_pquery(AMX* amx, const cell* params) {
	return sendQuery(amx, params, true, "mysql_pquery");
}

cell AMX_NATIVE_CALL n_mysql_tquery_format(AMX* amx, const cell* params) {
	return sendFormatted(amx, params, false, "mysql_tquery_format");
}

cell AMX_NATIVE_CALL n_mysql_pquery_format(AMX* amx, const cell* params) {
	return sendFormatted(amx, params, true, "mysql_pquery_format");
}

cell AMX_NATIVE_CALL n_mysql_send(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	if (connection == nullptr) {
		return false;
	}
	Builder query;
	std::string error;
	if (!formatQuery(amx, params, 2, 3, connection->backslashEscapes(), query, error)) {
		warn("mysql_send", error);
		return false;
	}
	return submit(amx, *connection, queryJob(std::move(query.text), Callback(), false));
}

cell AMX_NATIVE_CALL n_mysql_query(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	std::string query;
	if (connection == nullptr || !readString(amx, params[2], query)) {
		return 0;
	}
	return runSync(amx, *connection, queryJob(std::move(query), Callback(), false), optional(params, 3, 1) != 0);
}

cell AMX_NATIVE_CALL n_mysql_query_format(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	if (connection == nullptr) {
		return 0;
	}
	Builder query;
	std::string error;
	if (!formatQuery(amx, params, 2, 4, connection->backslashEscapes(), query, error)) {
		warn("mysql_query_format", error);
		return 0;
	}
	return runSync(amx, *connection, queryJob(std::move(query.text), Callback(), false), params[3] != 0);
}

cell AMX_NATIVE_CALL n_mysql_tquery_file(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	std::vector<std::string> queries;
	if (connection == nullptr || !readFile(amx, params[2], queries, "mysql_tquery_file")) {
		return false;
	}
	auto job = stepsJob(queries);
	int next = 0;
	if (!capture(amx, params, 3, 4, 5, job->callback, next, "mysql_tquery_file")) {
		return false;
	}
	return submit(amx, *connection, std::move(job));
}

cell AMX_NATIVE_CALL n_mysql_query_file(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	std::vector<std::string> queries;
	if (connection == nullptr || !readFile(amx, params[2], queries, "mysql_query_file")) {
		return 0;
	}
	return runSync(amx, *connection, stepsJob(queries), optional(params, 3, 0) != 0);
}

/**
 * # Cache
 */

cell AMX_NATIVE_CALL n_cache_get_row_count(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	return set != nullptr && writeCell(amx, params[1], cell(set->rows));
}

cell AMX_NATIVE_CALL n_cache_get_field_count(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	return set != nullptr && writeCell(amx, params[1], cell(set->columns.size()));
}

cell AMX_NATIVE_CALL n_cache_get_result_count(AMX* amx, const cell* params) {
	Result* result = currentResult(amx);
	return result != nullptr && writeCell(amx, params[1], cell(result->sets.size()));
}

cell AMX_NATIVE_CALL n_cache_get_field_name(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	if (set == nullptr || params[1] < 0 || size_t(params[1]) >= set->columns.size()) {
		writeString(amx, params[2], "", params[3]);
		return false;
	}
	return writeString(amx, params[2], set->columns[size_t(params[1])].name, params[3]) >= 0;
}

cell AMX_NATIVE_CALL n_cache_get_field_type(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	if (set == nullptr || params[1] < 0 || size_t(params[1]) >= set->columns.size()) {
		return InvalidFieldType;
	}
	return cell(set->columns[size_t(params[1])].type);
}

cell AMX_NATIVE_CALL n_cache_get_field_index(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	static std::string name;
	if (set == nullptr || !readString(amx, params[1], name)) {
		return -1;
	}
	return set->find(name);
}

cell AMX_NATIVE_CALL n_cache_set_result(AMX* amx, const cell* params) {
	Result* result = currentResult(amx);
	if (result == nullptr || params[1] < 0 || size_t(params[1]) >= result->sets.size()) {
		return false;
	}
	result->set = uint32_t(params[1]);
	return true;
}

cell AMX_NATIVE_CALL n_cache_get_value_index(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellAt(amx, params[1], int(params[2]), text, length) && writeText(amx, text, length, params[3], params[4]);
}

cell AMX_NATIVE_CALL n_cache_get_value_index_int(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellAt(amx, params[1], int(params[2]), text, length) && writeInteger(amx, text, length, params[3]);
}

cell AMX_NATIVE_CALL n_cache_get_value_index_float(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellAt(amx, params[1], int(params[2]), text, length) && writeFloat(amx, text, length, params[3]);
}

cell AMX_NATIVE_CALL n_cache_get_value_index_bool(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellAt(amx, params[1], int(params[2]), text, length) && writeBool(amx, text, length, params[3]);
}

cell AMX_NATIVE_CALL n_cache_is_value_index_null(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellAt(amx, params[1], int(params[2]), text, length) && writeCell(amx, params[3], text == nullptr ? 1 : 0);
}

cell AMX_NATIVE_CALL n_cache_get_value_index_length(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellAt(amx, params[1], int(params[2]), text, length) && text != nullptr ? cell(length) : -1;
}

cell AMX_NATIVE_CALL n_cache_get_value_name(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellByName(amx, params[1], params[2], text, length) && writeText(amx, text, length, params[3], params[4]);
}

cell AMX_NATIVE_CALL n_cache_get_value_name_int(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellByName(amx, params[1], params[2], text, length) && writeInteger(amx, text, length, params[3]);
}

cell AMX_NATIVE_CALL n_cache_get_value_name_float(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellByName(amx, params[1], params[2], text, length) && writeFloat(amx, text, length, params[3]);
}

cell AMX_NATIVE_CALL n_cache_get_value_name_bool(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellByName(amx, params[1], params[2], text, length) && writeBool(amx, text, length, params[3]);
}

cell AMX_NATIVE_CALL n_cache_is_value_name_null(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellByName(amx, params[1], params[2], text, length) && writeCell(amx, params[3], text == nullptr ? 1 : 0);
}

cell AMX_NATIVE_CALL n_cache_get_value_name_length(AMX* amx, const cell* params) {
	const char* text = nullptr;
	uint32_t length = 0;
	return cellByName(amx, params[1], params[2], text, length) && text != nullptr ? cell(length) : -1;
}

cell AMX_NATIVE_CALL n_cache_get_row(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	static std::string format;
	if (set == nullptr || params[1] < 0 || uint32_t(params[1]) >= set->rows || !readString(amx, params[2], format)) {
		return 0;
	}
	uint32_t row = uint32_t(params[1]);
	int count = arguments(params);
	int argument = 3;
	uint32_t column = 0;
	cell read = 0;
	for (size_t at = 0; at < format.size(); ++at) {
		char specifier = format[at];
		if (specifier == ' ') {
			continue;
		}
		cell size = 0;
		if (specifier == 's' && at + 1 < format.size() && format[at + 1] == '[') {
			size_t close = format.find(']', at);
			if (close == std::string::npos) {
				warn("cache_get_row", "the format \"" + format + "\" leaves a string size open");
				return read;
			}
			std::from_chars(format.data() + at + 2, format.data() + close, size);
			at = close;
		}
		if (column >= set->columns.size()) {
			warn("cache_get_row", "the format \"" + format + "\" reads more fields than the " + std::to_string(set->columns.size()) + " of the result");
			return read;
		}
		const char* text = nullptr;
		uint32_t length = 0;
		set->cell(row, column++, text, length);
		if (specifier == '-' || specifier == '_') {
			continue;
		}
		if (argument > count) {
			warn("cache_get_row", "the format \"" + format + "\" has more fields than variables");
			return read;
		}
		cell address = params[argument++];
		switch (specifier) {
			case 'i':
			case 'd':
				writeCell(amx, address, text == nullptr ? 0 : cell(toInteger(text, length)));
				break;
			case 'f': {
				float value = text == nullptr ? 0.0f : toFloat(text, length);
				writeCell(amx, address, amx_ftoc(value));
				break;
			}
			case 'b':
				writeCell(amx, address, text != nullptr && toBool(text, length));
				break;
			case 's':
				if (size <= 0) {
					warn("cache_get_row", "a string in \"" + format + "\" needs its size, as s[32]");
					return read;
				}
				writeString(amx, address, text == nullptr ? std::string_view() : std::string_view(text, length), size);
				break;
			default:
				warn("cache_get_row", std::string("unknown specifier ") + specifier + " in \"" + format + "\"");
				return read;
		}
		++read;
	}
	return read;
}

cell AMX_NATIVE_CALL n_cache_save(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return 0;
	}
	std::shared_ptr<Result> active = script->active.empty() ? script->current : script->active.back();
	if (!active) {
		return 0;
	}
	int id = script->nextCache++;
	script->caches[id] = std::move(active);
	return id;
}

cell AMX_NATIVE_CALL n_cache_delete(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return false;
	}
	auto found = script->caches.find(int(params[1]));
	if (found == script->caches.end()) {
		return false;
	}
	if (script->currentCache == found->first) {
		script->current.reset();
		script->currentCache = 0;
	}
	for (size_t index = 0; index != script->active.size(); ++index) {
		if (script->activeCaches[index] == found->first) {
			script->active[index].reset();
			script->activeCaches[index] = 0;
		}
	}
	script->caches.erase(found);
	return true;
}

cell AMX_NATIVE_CALL n_cache_set_active(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return false;
	}
	auto found = script->caches.find(int(params[1]));
	if (found == script->caches.end()) {
		return false;
	}
	setActive(*script, found->second, found->first);
	return true;
}

cell AMX_NATIVE_CALL n_cache_unset_active(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	if (script == nullptr) {
		return false;
	}
	setActive(*script, nullptr, 0);
	return true;
}

cell AMX_NATIVE_CALL n_cache_is_any_active(AMX* amx, const cell* params) {
	return currentResult(amx) != nullptr;
}

cell AMX_NATIVE_CALL n_cache_is_valid(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	return script != nullptr && script->caches.count(int(params[1])) != 0;
}

cell AMX_NATIVE_CALL n_cache_affected_rows(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	return set == nullptr ? -1 : cell(set->affectedRows);
}

cell AMX_NATIVE_CALL n_cache_insert_id(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	return set == nullptr ? -1 : cell(set->insertId);
}

cell AMX_NATIVE_CALL n_cache_warning_count(AMX* amx, const cell* params) {
	ResultSet* set = currentSet(amx);
	return set == nullptr ? -1 : cell(set->warnings);
}

cell AMX_NATIVE_CALL n_cache_get_query_exec_time(AMX* amx, const cell* params) {
	Result* result = currentResult(amx);
	if (result == nullptr) {
		return -1;
	}
	return cell(std::lround(optional(params, 1, 1) == 0 ? result->time : result->time * 1000.0));
}

cell AMX_NATIVE_CALL n_cache_get_query_string(AMX* amx, const cell* params) {
	Result* result = currentResult(amx);
	return writeString(amx, params[1], result == nullptr ? std::string_view() : std::string_view(result->query), params[2]) >= 0 && result != nullptr;
}

cell AMX_NATIVE_CALL n_cache_get_errno(AMX* amx, const cell* params) {
	Result* result = currentResult(amx);
	return result == nullptr ? -1 : result->error;
}

cell AMX_NATIVE_CALL n_cache_get_json_type(AMX* amx, const cell* params) {
	yyjson_val* value = jsonValue(amx, params[1], params[2], optional(params, 3, 0));
	if (value == nullptr) {
		return JsonNone;
	}
	switch (yyjson_get_type(value)) {
		case YYJSON_TYPE_NULL:
			return JsonNull;
		case YYJSON_TYPE_BOOL:
			return JsonBool;
		case YYJSON_TYPE_NUM:
			return yyjson_is_real(value) ? JsonFloat : JsonInt;
		case YYJSON_TYPE_STR:
			return JsonString;
		case YYJSON_TYPE_ARR:
			return JsonArray;
		case YYJSON_TYPE_OBJ:
			return JsonObject;
		default:
			return JsonNone;
	}
}

cell AMX_NATIVE_CALL n_cache_get_json_count(AMX* amx, const cell* params) {
	yyjson_val* value = jsonValue(amx, params[1], params[2], optional(params, 3, 0));
	if (yyjson_is_obj(value)) {
		return cell(yyjson_obj_size(value));
	}
	if (yyjson_is_arr(value)) {
		return cell(yyjson_arr_size(value));
	}
	return 0;
}

cell AMX_NATIVE_CALL n_cache_get_json_key(AMX* amx, const cell* params) {
	bool latin1 = false;
	yyjson_val* object = jsonValue(amx, params[1], params[2], optional(params, 6, 0), &latin1);
	if (!yyjson_is_obj(object) || params[3] < 0 || size_t(params[3]) >= yyjson_obj_size(object)) {
		writeString(amx, params[4], "", params[5]);
		return false;
	}
	yyjson_obj_iter iterator = yyjson_obj_iter_with(object);
	yyjson_val* key = nullptr;
	for (cell index = 0; index <= params[3]; ++index) {
		key = yyjson_obj_iter_next(&iterator);
	}
	return writeJsonText(amx, params[4], std::string_view(yyjson_get_str(key), yyjson_get_len(key)), params[5], latin1) >= 0;
}

cell AMX_NATIVE_CALL n_cache_get_json_value(AMX* amx, const cell* params) {
	bool latin1 = false;
	yyjson_val* value = jsonValue(amx, params[1], params[2], params[3], &latin1);
	if (value == nullptr || yyjson_is_null(value)) {
		return false;
	}
	if (yyjson_is_str(value)) {
		return writeJsonText(amx, params[4], std::string_view(yyjson_get_str(value), yyjson_get_len(value)), params[5], latin1) >= 0;
	}
	size_t length = 0;
	char* text = yyjson_val_write(value, YYJSON_WRITE_ALLOW_INVALID_UNICODE, &length);
	if (text == nullptr) {
		return false;
	}
	bool written = writeJsonText(amx, params[4], std::string_view(text, length), params[5], latin1) >= 0;
	std::free(text);
	return written;
}

cell AMX_NATIVE_CALL n_cache_get_json_int(AMX* amx, const cell* params) {
	yyjson_val* value = jsonValue(amx, params[1], params[2], params[3]);
	cell result = 0;
	if (yyjson_is_int(value)) {
		result = cell(yyjson_get_sint(value));
	} else if (yyjson_is_real(value)) {
		result = cell(yyjson_get_real(value));
	} else if (yyjson_is_bool(value)) {
		result = yyjson_get_bool(value) ? 1 : 0;
	} else if (yyjson_is_str(value)) {
		result = cell(toInteger(yyjson_get_str(value), uint32_t(yyjson_get_len(value))));
	} else {
		return false;
	}
	return writeCell(amx, params[4], result);
}

cell AMX_NATIVE_CALL n_cache_get_json_float(AMX* amx, const cell* params) {
	yyjson_val* value = jsonValue(amx, params[1], params[2], params[3]);
	float result = 0.0f;
	if (yyjson_is_num(value)) {
		result = float(yyjson_get_num(value));
	} else if (yyjson_is_bool(value)) {
		result = yyjson_get_bool(value) ? 1.0f : 0.0f;
	} else if (yyjson_is_str(value)) {
		result = toFloat(yyjson_get_str(value), uint32_t(yyjson_get_len(value)));
	} else {
		return false;
	}
	return writeCell(amx, params[4], amx_ftoc(result));
}

cell AMX_NATIVE_CALL n_cache_get_json_bool(AMX* amx, const cell* params) {
	yyjson_val* value = jsonValue(amx, params[1], params[2], params[3]);
	bool result = false;
	if (yyjson_is_bool(value)) {
		result = yyjson_get_bool(value);
	} else if (yyjson_is_num(value)) {
		result = yyjson_get_num(value) != 0.0;
	} else if (yyjson_is_str(value)) {
		result = toBool(yyjson_get_str(value), uint32_t(yyjson_get_len(value)));
	} else {
		return false;
	}
	return writeCell(amx, params[4], result ? 1 : 0);
}

/**
 * # ORM
 */

cell AMX_NATIVE_CALL n_orm_create(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	Connection* connection = connectionOf(params[2]);
	if (script == nullptr || connection == nullptr) {
		return 0;
	}
	Orm orm;
	orm.connection = connection->id();
	if (!readString(amx, params[1], orm.table) || orm.table.empty()) {
		warn("orm_create", "the table has no name");
		return 0;
	}
	int id = script->nextOrm++;
	script->orms.emplace(id, std::move(orm));
	return id;
}

cell AMX_NATIVE_CALL n_orm_destroy(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	return script != nullptr && script->orms.erase(int(params[1])) != 0;
}

cell AMX_NATIVE_CALL n_orm_errno(AMX* amx, const cell* params) {
	Orm* orm = ormOf(amx, params[1]);
	return orm == nullptr ? OrmInvalid : orm->error;
}

cell AMX_NATIVE_CALL n_orm_apply_cache(AMX* amx, const cell* params) {
	Orm* orm = ormOf(amx, params[1]);
	Result* result = currentResult(amx);
	cell index = optional(params, 3, 0);
	if (orm == nullptr || result == nullptr || index < 0 || size_t(index) >= result->sets.size()) {
		return false;
	}
	const ResultSet& set = result->sets[size_t(index)];
	if (params[2] < 0 || uint32_t(params[2]) >= set.rows) {
		return false;
	}
	uint32_t row = uint32_t(params[2]);
	if (orm->hasKey) {
		ormRead(amx, orm->key, set, row);
	}
	for (const OrmVariable& variable : orm->variables) {
		ormRead(amx, variable, set, row);
	}
	return true;
}

cell AMX_NATIVE_CALL n_orm_select(AMX* amx, const cell* params) {
	return ormSend(amx, params, OrmAction::Select, "orm_select");
}

cell AMX_NATIVE_CALL n_orm_update(AMX* amx, const cell* params) {
	return ormSend(amx, params, OrmAction::Update, "orm_update");
}

cell AMX_NATIVE_CALL n_orm_insert(AMX* amx, const cell* params) {
	return ormSend(amx, params, OrmAction::Insert, "orm_insert");
}

cell AMX_NATIVE_CALL n_orm_delete(AMX* amx, const cell* params) {
	return ormSend(amx, params, OrmAction::Delete, "orm_delete");
}

cell AMX_NATIVE_CALL n_orm_save(AMX* amx, const cell* params) {
	return ormSend(amx, params, OrmAction::None, "orm_save");
}

cell AMX_NATIVE_CALL n_orm_addvar_int(AMX* amx, const cell* params) {
	return ormAddVariable(amx, params, 'i', 1, 3, "orm_addvar_int");
}

cell AMX_NATIVE_CALL n_orm_addvar_float(AMX* amx, const cell* params) {
	return ormAddVariable(amx, params, 'f', 1, 3, "orm_addvar_float");
}

cell AMX_NATIVE_CALL n_orm_addvar_string(AMX* amx, const cell* params) {
	if (params[3] <= 0) {
		warn("orm_addvar_string", "the size of the string is not valid");
		return false;
	}
	return ormAddVariable(amx, params, 's', params[3], 4, "orm_addvar_string");
}

cell AMX_NATIVE_CALL n_orm_clear_vars(AMX* amx, const cell* params) {
	Orm* orm = ormOf(amx, params[1]);
	if (orm == nullptr) {
		return false;
	}
	for (const OrmVariable& variable : orm->variables) {
		ormWrite(amx, variable, nullptr, 0);
	}
	if (orm->hasKey) {
		ormWrite(amx, orm->key, nullptr, 0);
	}
	return true;
}

cell AMX_NATIVE_CALL n_orm_delvar(AMX* amx, const cell* params) {
	Orm* orm = ormOf(amx, params[1]);
	std::string name;
	if (orm == nullptr || !readString(amx, params[2], name)) {
		return false;
	}
	if (orm->hasKey && orm->key.name == name) {
		orm->hasKey = false;
		orm->key = OrmVariable();
		return true;
	}
	auto found = std::find_if(orm->variables.begin(), orm->variables.end(), [&](const OrmVariable& variable) {
		return variable.name == name;
	});
	if (found == orm->variables.end()) {
		return false;
	}
	orm->variables.erase(found);
	return true;
}

cell AMX_NATIVE_CALL n_orm_setkey(AMX* amx, const cell* params) {
	Orm* orm = ormOf(amx, params[1]);
	std::string name;
	if (orm == nullptr || !readString(amx, params[2], name)) {
		return false;
	}
	auto found = std::find_if(orm->variables.begin(), orm->variables.end(), [&](const OrmVariable& variable) {
		return variable.name == name;
	});
	if (found == orm->variables.end()) {
		warn("orm_setkey", "the ORM has no variable for " + name);
		return false;
	}
	OrmVariable key = std::move(*found);
	orm->variables.erase(found);
	if (orm->hasKey) {
		orm->variables.push_back(std::move(orm->key));
	}
	orm->key = std::move(key);
	orm->hasKey = true;
	return true;
}

/**
 * # Builders
 */

cell AMX_NATIVE_CALL n_mysql_builder_create(AMX* amx, const cell* params) {
	Connection* connection = connectionOf(params[1]);
	Script* script = scriptOf(amx);
	if (connection == nullptr || script == nullptr) {
		return 0;
	}
	Builder builder;
	builder.connection = connection->id();
	if (arguments(params) >= 2) {
		std::string error;
		if (!formatQuery(amx, params, 2, 3, connection->backslashEscapes(), builder, error)) {
			warn("mysql_builder_create", error);
			return 0;
		}
	}
	int id = script->nextBuilder++;
	script->builders.emplace(id, std::move(builder));
	return id;
}

cell AMX_NATIVE_CALL n_mysql_builder_append(AMX* amx, const cell* params) {
	Builder* builder = builderOf(amx, params[1]);
	Connection* connection = builder == nullptr ? nullptr : connectionOf(builder->connection);
	if (connection == nullptr) {
		return false;
	}
	size_t size = builder->text.size();
	std::string error;
	if (!formatQuery(amx, params, 2, 3, connection->backslashEscapes(), *builder, error)) {
		builder->cut(size);
		warn("mysql_builder_append", error);
		return false;
	}
	return true;
}

cell AMX_NATIVE_CALL n_mysql_builder_trim(AMX* amx, const cell* params) {
	Builder* builder = builderOf(amx, params[1]);
	if (builder == nullptr || params[2] < 0) {
		return false;
	}
	builder->cut(builder->text.size() - std::min(builder->text.size(), size_t(params[2])));
	return true;
}

cell AMX_NATIVE_CALL n_mysql_builder_length(AMX* amx, const cell* params) {
	Builder* builder = builderOf(amx, params[1]);
	return builder == nullptr ? -1 : cell(builder->text.size());
}

cell AMX_NATIVE_CALL n_mysql_builder_clear(AMX* amx, const cell* params) {
	Builder* builder = builderOf(amx, params[1]);
	if (builder == nullptr) {
		return false;
	}
	builder->cut(0);
	return true;
}

cell AMX_NATIVE_CALL n_mysql_builder_destroy(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	return script != nullptr && script->builders.erase(int(params[1])) != 0;
}

cell sendBuilder(AMX* amx, const cell* params, bool parallel, const char* native) {
	Script* script = scriptOf(amx);
	Builder* builder = builderOf(amx, params[1]);
	Connection* connection = builder == nullptr ? nullptr : connectionOf(builder->connection);
	if (connection == nullptr) {
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 2, 3, 4, callback, next, native)) {
		return false;
	}
	std::string query = std::move(builder->text);
	script->builders.erase(int(params[1]));
	return submit(amx, *connection, queryJob(std::move(query), std::move(callback), parallel));
}

cell AMX_NATIVE_CALL n_mysql_builder_tquery(AMX* amx, const cell* params) {
	return sendBuilder(amx, params, false, "mysql_builder_tquery");
}

cell AMX_NATIVE_CALL n_mysql_builder_pquery(AMX* amx, const cell* params) {
	return sendBuilder(amx, params, true, "mysql_builder_pquery");
}

cell AMX_NATIVE_CALL n_mysql_builder_query(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	Builder* builder = builderOf(amx, params[1]);
	Connection* connection = builder == nullptr ? nullptr : connectionOf(builder->connection);
	if (connection == nullptr) {
		return 0;
	}
	std::string query = std::move(builder->text);
	script->builders.erase(int(params[1]));
	return runSync(amx, *connection, queryJob(std::move(query), Callback(), false), optional(params, 2, 1) != 0);
}

/**
 * # Prepared statements and batches
 */

cell AMX_NATIVE_CALL n_mysql_stmt_prepare(AMX* amx, const cell* params) {
	static std::string pattern;
	Connection* connection = connectionOf(params[1]);
	Script* script = scriptOf(amx);
	if (connection == nullptr || script == nullptr || !readString(amx, params[2], pattern)) {
		return 0;
	}
	PreparedStatement prepared;
	std::string error;
	if (!parseStatement(pattern, prepared.sql, prepared.types, error)) {
		warn("mysql_stmt_prepare", error);
		return 0;
	}
	prepared.connection = connection->id();
	prepared.key = ++state().statementSerial;
	auto job = std::make_unique<Job>();
	job->kind = JobKind::Prepare;
	job->query = prepared.sql;
	job->statement = prepared.key;
	job->rows = std::make_unique<Rows>();
	job->rows->init(prepared.types);
	if (!submit(amx, *connection, std::move(job))) {
		return 0;
	}
	int id = script->nextStatement++;
	script->statements.emplace(id, std::move(prepared));
	return id;
}

cell AMX_NATIVE_CALL n_mysql_stmt_execute(AMX* amx, const cell* params) {
	PreparedStatement* prepared = statementOf(amx, params[1]);
	Connection* connection = prepared == nullptr ? nullptr : connectionOf(prepared->connection);
	if (connection == nullptr) {
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 2, 3, 4, callback, next, "mysql_stmt_execute", false)) {
		return false;
	}
	auto rows = statementRow(amx, params, next, *prepared, "mysql_stmt_execute");
	if (!rows) {
		return false;
	}
	auto job = statementJob(*prepared, std::move(rows), false);
	job->callback = std::move(callback);
	return submit(amx, *connection, std::move(job));
}

cell AMX_NATIVE_CALL n_mysql_stmt_query(AMX* amx, const cell* params) {
	PreparedStatement* prepared = statementOf(amx, params[1]);
	Connection* connection = prepared == nullptr ? nullptr : connectionOf(prepared->connection);
	if (connection == nullptr) {
		return 0;
	}
	auto rows = statementRow(amx, params, 3, *prepared, "mysql_stmt_query");
	if (!rows) {
		return 0;
	}
	return runSync(amx, *connection, statementJob(*prepared, std::move(rows), false), params[2] != 0);
}

cell AMX_NATIVE_CALL n_mysql_stmt_close(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	PreparedStatement* prepared = statementOf(amx, params[1]);
	if (prepared == nullptr) {
		return false;
	}
	Connection* connection = connectionOf(prepared->connection);
	if (connection != nullptr) {
		auto job = std::make_unique<Job>();
		job->kind = JobKind::CloseStatement;
		job->statement = prepared->key;
		job->connection = connection->id();
		connection->submit(std::move(job));
	}
	for (auto entry = script->batches.begin(); entry != script->batches.end();) {
		if (entry->second.statement == int(params[1])) {
			entry = script->batches.erase(entry);
		} else {
			++entry;
		}
	}
	script->statements.erase(int(params[1]));
	return true;
}

cell AMX_NATIVE_CALL n_mysql_batch_create(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	PreparedStatement* prepared = statementOf(amx, params[1]);
	if (prepared == nullptr) {
		return 0;
	}
	int id = script->nextBatch++;
	Batch& batch = script->batches[id];
	batch.statement = int(params[1]);
	batch.rows.init(prepared->types);
	return id;
}

cell AMX_NATIVE_CALL n_mysql_batch_add_row(AMX* amx, const cell* params) {
	Batch* batch = batchOf(amx, params[1]);
	PreparedStatement* prepared = batch == nullptr ? nullptr : statementOf(amx, batch->statement);
	if (prepared == nullptr) {
		return false;
	}
	std::string error;
	if (!readRow(amx, params, 2, prepared->types, batch->rows, error)) {
		warn("mysql_batch_add_row", error);
		return false;
	}
	return true;
}

cell AMX_NATIVE_CALL n_mysql_batch_rows(AMX* amx, const cell* params) {
	Batch* batch = batchOf(amx, params[1]);
	return batch == nullptr ? -1 : cell(batch->rows.count);
}

std::unique_ptr<Job> takeBatch(AMX* amx, cell id, Connection*& connection) {
	Script* script = scriptOf(amx);
	Batch* batch = batchOf(amx, id);
	PreparedStatement* prepared = batch == nullptr ? nullptr : statementOf(amx, batch->statement);
	connection = prepared == nullptr ? nullptr : connectionOf(prepared->connection);
	if (connection == nullptr) {
		if (batch != nullptr) {
			script->batches.erase(int(id));
		}
		return nullptr;
	}
	auto rows = std::make_unique<Rows>(std::move(batch->rows));
	auto job = statementJob(*prepared, std::move(rows), true);
	script->batches.erase(int(id));
	return job;
}

cell AMX_NATIVE_CALL n_mysql_batch_execute(AMX* amx, const cell* params) {
	Batch* batch = batchOf(amx, params[1]);
	if (batch == nullptr) {
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 2, 3, 4, callback, next, "mysql_batch_execute")) {
		return false;
	}
	Connection* connection = nullptr;
	auto job = takeBatch(amx, params[1], connection);
	if (!job) {
		return false;
	}
	if (job->rows->count == 0 && callback.empty()) {
		return true;
	}
	job->callback = std::move(callback);
	return submit(amx, *connection, std::move(job));
}

cell AMX_NATIVE_CALL n_mysql_batch_query(AMX* amx, const cell* params) {
	Connection* connection = nullptr;
	auto job = takeBatch(amx, params[1], connection);
	if (!job) {
		return 0;
	}
	return runSync(amx, *connection, std::move(job), optional(params, 2, 1) != 0);
}

cell AMX_NATIVE_CALL n_mysql_batch_destroy(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	return script != nullptr && script->batches.erase(int(params[1])) != 0;
}

/**
 * # Transactions
 */

cell AMX_NATIVE_CALL n_mysql_transaction_create(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	Connection* connection = connectionOf(params[1]);
	if (script == nullptr || connection == nullptr) {
		return 0;
	}
	int id = script->nextTransaction++;
	script->transactions[id].connection = connection->id();
	return id;
}

cell AMX_NATIVE_CALL n_mysql_transaction_add(AMX* amx, const cell* params) {
	Transaction* transaction = transactionOf(amx, params[1]);
	Connection* connection = transaction == nullptr ? nullptr : connectionOf(transaction->connection);
	if (connection == nullptr) {
		return false;
	}
	Builder query;
	std::string error;
	if (!formatQuery(amx, params, 2, 3, connection->backslashEscapes(), query, error)) {
		warn("mysql_transaction_add", error);
		return false;
	}
	Step step;
	step.query = std::move(query.text);
	transaction->steps.push_back(std::move(step));
	return true;
}

cell AMX_NATIVE_CALL n_mysql_transaction_add_stmt(AMX* amx, const cell* params) {
	Transaction* transaction = transactionOf(amx, params[1]);
	PreparedStatement* prepared = statementOf(amx, params[2]);
	if (transaction == nullptr || prepared == nullptr) {
		return false;
	}
	if (prepared->connection != transaction->connection) {
		warn("mysql_transaction_add_stmt", "the statement belongs to another handle");
		return false;
	}
	auto rows = statementRow(amx, params, 3, *prepared, "mysql_transaction_add_stmt");
	if (!rows) {
		return false;
	}
	transaction->steps.push_back({ prepared->sql, prepared->key, std::move(rows) });
	return true;
}

cell AMX_NATIVE_CALL n_mysql_transaction_steps(AMX* amx, const cell* params) {
	Transaction* transaction = transactionOf(amx, params[1]);
	return transaction == nullptr ? -1 : cell(transaction->steps.size());
}

std::unique_ptr<Job> takeTransaction(AMX* amx, cell id, Connection*& connection) {
	Script* script = scriptOf(amx);
	Transaction* transaction = transactionOf(amx, id);
	connection = transaction == nullptr ? nullptr : connectionOf(transaction->connection);
	if (transaction == nullptr) {
		return nullptr;
	}
	auto job = std::make_unique<Job>();
	job->kind = JobKind::Steps;
	job->transaction = true;
	job->steps = std::move(transaction->steps);
	job->query = "a transaction of " + std::to_string(job->steps.size()) + " statement" + (job->steps.size() == 1 ? "" : "s");
	script->transactions.erase(int(id));
	if (connection == nullptr || job->steps.empty()) {
		return nullptr;
	}
	return job;
}

cell AMX_NATIVE_CALL n_mysql_transaction_execute(AMX* amx, const cell* params) {
	if (transactionOf(amx, params[1]) == nullptr) {
		return false;
	}
	Callback callback;
	int next = 0;
	if (!capture(amx, params, 2, 3, 4, callback, next, "mysql_transaction_execute")) {
		return false;
	}
	Connection* connection = nullptr;
	auto job = takeTransaction(amx, params[1], connection);
	if (!job) {
		return false;
	}
	job->callback = std::move(callback);
	return submit(amx, *connection, std::move(job));
}

cell AMX_NATIVE_CALL n_mysql_transaction_query(AMX* amx, const cell* params) {
	Connection* connection = nullptr;
	auto job = takeTransaction(amx, params[1], connection);
	if (!job) {
		return 0;
	}
	return runSync(amx, *connection, std::move(job), optional(params, 2, 1) != 0);
}

cell AMX_NATIVE_CALL n_mysql_transaction_destroy(AMX* amx, const cell* params) {
	Script* script = scriptOf(amx);
	return script != nullptr && script->transactions.erase(int(params[1])) != 0;
}

/**
 * # Passwords
 */

cell AMX_NATIVE_CALL n_mysql_hash_argon2(AMX* amx, const cell* params) {
	State& s = state();
	auto job = std::make_unique<PasswordJob>();
	job->work = PasswordWork::Argon2;
	job->memory = s.argon2Memory;
	job->iterations = s.argon2Iterations;
	job->parallelism = s.argon2Parallelism;
	if (!readString(amx, params[1], job->password)) {
		return false;
	}
	return passwordWork(amx, params, std::move(job), 2, "mysql_hash_argon2");
}

cell AMX_NATIVE_CALL n_mysql_hash_bcrypt(AMX* amx, const cell* params) {
	auto job = std::make_unique<PasswordJob>();
	job->work = PasswordWork::Bcrypt;
	job->cost = state().bcryptCost;
	if (!readString(amx, params[1], job->password)) {
		return false;
	}
	return passwordWork(amx, params, std::move(job), 2, "mysql_hash_bcrypt");
}

cell AMX_NATIVE_CALL n_mysql_verify_password(AMX* amx, const cell* params) {
	auto job = std::make_unique<PasswordJob>();
	job->work = PasswordWork::Verify;
	if (!readString(amx, params[1], job->password) || !readString(amx, params[2], job->hash)) {
		return false;
	}
	return passwordWork(amx, params, std::move(job), 3, "mysql_verify_password");
}

cell AMX_NATIVE_CALL n_mysql_argon2_costs(AMX* amx, const cell* params) {
	if (params[1] < 8192 || params[1] > 1048576 || params[2] < 1 || params[2] > 16 || params[3] < 1 || params[3] > 8) {
		return false;
	}
	State& s = state();
	s.argon2Memory = uint32_t(params[1]);
	s.argon2Iterations = uint32_t(params[2]);
	s.argon2Parallelism = uint32_t(params[3]);
	return true;
}

cell AMX_NATIVE_CALL n_mysql_bcrypt_cost(AMX* amx, const cell* params) {
	if (params[1] < 4 || params[1] > 20) {
		return false;
	}
	state().bcryptCost = uint32_t(params[1]);
	return true;
}

const AMX_NATIVE_INFO natives[] = {
	{ "mysql_connect", n_mysql_connect },
	{ "mysql_connect_file", n_mysql_connect_file },
	{ "mysql_close", n_mysql_close },
	{ "mysql_unprocessed_queries", n_mysql_unprocessed_queries },
	{ "mysql_global_options", n_mysql_global_options },
	{ "mysql_init_options", n_mysql_init_options },
	{ "mysql_set_option", n_mysql_set_option },
	{ "mysql_log", n_mysql_log },
	{ "mysql_errno", n_mysql_errno },
	{ "mysql_error", n_mysql_error },
	{ "mysql_escape_string", n_mysql_escape_string },
	{ "mysql_format", n_mysql_format },
	{ "mysql_set_charset", n_mysql_set_charset },
	{ "mysql_get_charset", n_mysql_get_charset },
	{ "mysql_stat", n_mysql_stat },
	{ "mysql_is_connected", n_mysql_is_connected },
	{ "mysql_get_tls", n_mysql_get_tls },
	{ "mysql_stats", n_mysql_stats },
	{ "mysql_tquery", n_mysql_tquery },
	{ "mysql_pquery", n_mysql_pquery },
	{ "mysql_query", n_mysql_query },
	{ "mysql_tquery_format", n_mysql_tquery_format },
	{ "mysql_pquery_format", n_mysql_pquery_format },
	{ "mysql_query_format", n_mysql_query_format },
	{ "mysql_send", n_mysql_send },
	{ "mysql_tquery_file", n_mysql_tquery_file },
	{ "mysql_query_file", n_mysql_query_file },
	{ "cache_get_row_count", n_cache_get_row_count },
	{ "cache_get_field_count", n_cache_get_field_count },
	{ "cache_get_result_count", n_cache_get_result_count },
	{ "cache_get_field_name", n_cache_get_field_name },
	{ "cache_get_field_type", n_cache_get_field_type },
	{ "cache_get_field_index", n_cache_get_field_index },
	{ "cache_set_result", n_cache_set_result },
	{ "cache_get_value_index", n_cache_get_value_index },
	{ "cache_get_value_index_int", n_cache_get_value_index_int },
	{ "cache_get_value_index_float", n_cache_get_value_index_float },
	{ "cache_get_value_index_bool", n_cache_get_value_index_bool },
	{ "cache_is_value_index_null", n_cache_is_value_index_null },
	{ "cache_get_value_index_length", n_cache_get_value_index_length },
	{ "cache_get_value_name", n_cache_get_value_name },
	{ "cache_get_value_name_int", n_cache_get_value_name_int },
	{ "cache_get_value_name_float", n_cache_get_value_name_float },
	{ "cache_get_value_name_bool", n_cache_get_value_name_bool },
	{ "cache_is_value_name_null", n_cache_is_value_name_null },
	{ "cache_get_value_name_length", n_cache_get_value_name_length },
	{ "cache_get_row", n_cache_get_row },
	{ "cache_save", n_cache_save },
	{ "cache_delete", n_cache_delete },
	{ "cache_set_active", n_cache_set_active },
	{ "cache_unset_active", n_cache_unset_active },
	{ "cache_is_any_active", n_cache_is_any_active },
	{ "cache_is_valid", n_cache_is_valid },
	{ "cache_affected_rows", n_cache_affected_rows },
	{ "cache_insert_id", n_cache_insert_id },
	{ "cache_warning_count", n_cache_warning_count },
	{ "cache_get_query_exec_time", n_cache_get_query_exec_time },
	{ "cache_get_query_string", n_cache_get_query_string },
	{ "cache_get_errno", n_cache_get_errno },
	{ "cache_get_json_type", n_cache_get_json_type },
	{ "cache_get_json_count", n_cache_get_json_count },
	{ "cache_get_json_key", n_cache_get_json_key },
	{ "cache_get_json_value", n_cache_get_json_value },
	{ "cache_get_json_int", n_cache_get_json_int },
	{ "cache_get_json_float", n_cache_get_json_float },
	{ "cache_get_json_bool", n_cache_get_json_bool },
	{ "orm_create", n_orm_create },
	{ "orm_destroy", n_orm_destroy },
	{ "orm_errno", n_orm_errno },
	{ "orm_apply_cache", n_orm_apply_cache },
	{ "orm_select", n_orm_select },
	{ "orm_update", n_orm_update },
	{ "orm_insert", n_orm_insert },
	{ "orm_delete", n_orm_delete },
	{ "orm_save", n_orm_save },
	{ "orm_addvar_int", n_orm_addvar_int },
	{ "orm_addvar_float", n_orm_addvar_float },
	{ "orm_addvar_string", n_orm_addvar_string },
	{ "orm_clear_vars", n_orm_clear_vars },
	{ "orm_delvar", n_orm_delvar },
	{ "orm_setkey", n_orm_setkey },
	{ "mysql_builder_create", n_mysql_builder_create },
	{ "mysql_builder_append", n_mysql_builder_append },
	{ "mysql_builder_trim", n_mysql_builder_trim },
	{ "mysql_builder_length", n_mysql_builder_length },
	{ "mysql_builder_clear", n_mysql_builder_clear },
	{ "mysql_builder_destroy", n_mysql_builder_destroy },
	{ "mysql_builder_tquery", n_mysql_builder_tquery },
	{ "mysql_builder_pquery", n_mysql_builder_pquery },
	{ "mysql_builder_query", n_mysql_builder_query },
	{ "mysql_stmt_prepare", n_mysql_stmt_prepare },
	{ "mysql_stmt_execute", n_mysql_stmt_execute },
	{ "mysql_stmt_query", n_mysql_stmt_query },
	{ "mysql_stmt_close", n_mysql_stmt_close },
	{ "mysql_batch_create", n_mysql_batch_create },
	{ "mysql_batch_add_row", n_mysql_batch_add_row },
	{ "mysql_batch_rows", n_mysql_batch_rows },
	{ "mysql_batch_execute", n_mysql_batch_execute },
	{ "mysql_batch_query", n_mysql_batch_query },
	{ "mysql_batch_destroy", n_mysql_batch_destroy },
	{ "mysql_transaction_create", n_mysql_transaction_create },
	{ "mysql_transaction_add", n_mysql_transaction_add },
	{ "mysql_transaction_add_stmt", n_mysql_transaction_add_stmt },
	{ "mysql_transaction_steps", n_mysql_transaction_steps },
	{ "mysql_transaction_execute", n_mysql_transaction_execute },
	{ "mysql_transaction_query", n_mysql_transaction_query },
	{ "mysql_transaction_destroy", n_mysql_transaction_destroy },
	{ "mysql_hash_argon2", n_mysql_hash_argon2 },
	{ "mysql_hash_bcrypt", n_mysql_hash_bcrypt },
	{ "mysql_verify_password", n_mysql_verify_password },
	{ "mysql_argon2_costs", n_mysql_argon2_costs },
	{ "mysql_bcrypt_cost", n_mysql_bcrypt_cost },
};

}

void applyOrm(Script& script, Job& job) {
	auto found = script.orms.find(job.orm);
	if (found == script.orms.end()) {
		return;
	}
	Orm& orm = found->second;
	Result& result = *job.result;
	ResultSet* set = result.sets.empty() ? nullptr : &result.sets.front();
	orm.error = OrmOk;
	if (job.action == OrmAction::Select) {
		if (set == nullptr || set->rows == 0) {
			orm.error = OrmNoData;
			return;
		}
		for (const OrmVariable& variable : orm.variables) {
			ormRead(script.amx, variable, *set, 0);
		}
	} else if (job.action == OrmAction::Insert && set != nullptr && set->insertId != 0 && orm.hasKey && orm.key.type == 'i') {
		writeCell(script.amx, orm.key.address, cell(set->insertId));
	}
}

void registerNatives(AMX* amx) {
	amx::Register(amx, natives, int(sizeof natives / sizeof natives[0]));
}

}
