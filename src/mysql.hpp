#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "amx.hpp"

typedef struct st_mysql MYSQL;
typedef struct st_mysql_stmt MYSQL_STMT;
struct yyjson_doc;
struct ICore;
struct IPawnComponent;

namespace mysqlcomponent {

using Clock = std::chrono::steady_clock;

/**
 * @brief      The levels of `mysql_log`.
 */
enum LogFlag : int {
	LogNone = 0,
	LogDebug = 1,
	LogInfo = 2,
	LogWarning = 4,
	LogError = 8
};

/**
 * @brief      How to reach a database: the server, the account, the default database, the character
 *             set of the text the scripts send and read, whether a query may hold several statements,
 *             how many connections answer parallel queries, whether a failed query still calls its
 *             public, the connect, read and write timeouts in seconds, the time in milliseconds from
 *             which a query is logged as slow, the limits a query must pass to be sent (its length,
 *             the queries waiting, the queries in the last second, `0` for none), and the TLS of the
 *             connection: whether it is required, whether the certificate of the server is verified,
 *             the certificate authorities and revocation lists, the certificate and key of the client,
 *             the ciphers, the versions and the fingerprint the certificate of the server must have.
 */
struct Settings {
	std::string host = "127.0.0.1";
	std::string user = "root";
	std::string password;
	std::string database;
	unsigned port = 3306;
	std::string charset = "latin1";
	bool multiStatements = false;
	bool autoReconnect = true;
	int pool = 4;
	bool errorCallback = false;
	unsigned timeout = 5;
	unsigned readTimeout = 0;
	unsigned writeTimeout = 0;
	double slowQuery = 0.0;
	size_t maxQueryLength = 0;
	size_t maxPending = 0;
	size_t maxPerSecond = 0;
	bool ssl = false;
	bool sslVerify = false;
	std::string sslCa;
	std::string sslCaPath;
	std::string sslCert;
	std::string sslKey;
	std::string sslCrl;
	std::string sslCrlPath;
	std::string sslCipher;
	std::string tlsVersion;
	std::string sslFingerprint;

	bool tls() const {
		return ssl || sslVerify || !sslCa.empty() || !sslCaPath.empty() || !sslCert.empty() || !sslKey.empty() || !sslCrl.empty() || !sslCrlPath.empty() || !sslCipher.empty() || !tlsVersion.empty() || !sslFingerprint.empty();
	}

	std::string identity() const;
};

/**
 * @brief      A column of a result: its name as the query gave it and its type in the protocol.
 */
struct Column {
	std::string name;
	uint32_t type = 0;
};

/**
 * @brief      A JSON cell parsed when a script first reads it.
 */
struct JsonCell {
	yyjson_doc* doc = nullptr;
	JsonCell() = default;
	JsonCell(const JsonCell&) = delete;
	JsonCell& operator=(const JsonCell&) = delete;
	~JsonCell();
};

/**
 * @brief      The rows of one statement, copied out of the client library on the worker thread: the
 *             cells of every row one after the other in `data`, each with a zero byte at its end, and
 *             where each one ends in `ends`. A NULL takes no byte. `names` takes a lower case column
 *             name to its index. `latin1` tells that the text is in Windows-1252, which JSON is
 *             converted from and to.
 */
struct ResultSet {
	std::vector<Column> columns;
	std::unordered_map<std::string, uint32_t> names;
	uint32_t rows = 0;
	std::vector<uint32_t> ends;
	std::string data;
	uint64_t affectedRows = 0;
	uint64_t insertId = 0;
	uint32_t warnings = 0;
	bool latin1 = false;
	std::vector<std::unique_ptr<JsonCell>> json;

	ResultSet() = default;
	ResultSet(const ResultSet&) = delete;
	ResultSet& operator=(const ResultSet&) = delete;
	ResultSet(ResultSet&&) = default;
	ResultSet& operator=(ResultSet&&) = default;

	int find(std::string_view name) const;
	bool cell(uint32_t row, uint32_t column, const char*& text, uint32_t& length) const;
};

/**
 * @brief      What a query gave: one set for each statement that ran, the set the script reads, the
 *             error of the statement that failed, the text of the query, and the milliseconds it
 *             waited in the queue and took to run. A connect fills `server` and `tls`, the TLS
 *             version and cipher, or empty when the link is not encrypted.
 */
struct Result {
	std::vector<ResultSet> sets;
	uint32_t set = 0;
	int error = 0;
	std::string message;
	std::string sqlstate;
	std::string query;
	double wait = 0.0;
	double time = 0.0;
	int connection = 0;
	std::string server;
	std::string tls;
};

/**
 * @brief      A value a public receives, captured when the query is sent: `c` a cell, `s` a text,
 *             `a` an array of cells, `r` the address of a variable of the script.
 */
struct CallbackArgument {
	char kind = 'c';
	cell value = 0;
	std::string text;
	std::vector<cell> array;
};

/**
 * @brief      A public to call when work is done, its index in the script, and its values.
 */
struct Callback {
	std::string name;
	int index = -1;
	std::vector<CallbackArgument> arguments;

	bool empty() const {
		return name.empty();
	}
};

enum class JobKind {
	Query,
	Connect,
	Prepare,
	Statement,
	CloseStatement,
	Steps,
	Stat
};

/**
 * @brief      The values of a prepared statement for any number of rows, one column for each
 *             placeholder. `types` has a letter for each: `i` an integer, `u` an unsigned one, `f` a
 *             float, `s` a text. A column keeps its numbers in `integers` or `floats`, or its texts as
 *             offsets and lengths into `text`, so a batch is bound as arrays.
 */
struct Rows {
	uint32_t count = 0;
	std::string types;
	std::vector<std::vector<int32_t>> integers;
	std::vector<std::vector<float>> floats;
	std::vector<std::vector<uint32_t>> offsets;
	std::vector<std::vector<unsigned long>> lengths;
	std::string text;

	void init(const std::string& kinds);
	size_t bytes() const;
	size_t rowBytes(uint32_t row) const;
};

/**
 * @brief      One statement of a transaction or a file: a text, or a prepared statement by its key
 *             with its text and the values of one row.
 */
struct Step {
	std::string query;
	uint64_t statement = 0;
	std::unique_ptr<Rows> rows;
};

enum class OrmAction {
	None,
	Select,
	Update,
	Insert,
	Delete
};

/**
 * @brief      A query on its way: the script that sent it, the public to call when it is done,
 *             whether any connection of the pool may run it, and whether the game thread waits for
 *             it. A prepared statement carries the key its connection keeps it by, in `statement`,
 *             its text in `query`, its values in `rows`, and whether they are a batch. Steps run in
 *             order, in a transaction when `transaction` is set. `orm` and `action` name the ORM the
 *             result is given to before its public.
 */
struct Job {
	JobKind kind = JobKind::Query;
	AMX* amx = nullptr;
	uint64_t owner = 0;
	int connection = 0;
	std::string query;
	Callback callback;
	bool parallel = false;
	bool sync = false;
	bool finished = false;
	uint64_t statement = 0;
	bool batch = false;
	std::unique_ptr<Rows> rows;
	std::vector<Step> steps;
	bool transaction = false;
	int orm = 0;
	OrmAction action = OrmAction::None;
	Clock::time_point queued;
	Clock::time_point started;
	Clock::time_point ended;
	std::shared_ptr<Result> result;
};

/**
 * @brief      A database handle: one connection that runs the ordered queries one after another, and a
 *             pool of connections that share the parallel ones. Every connection lives on a thread of
 *             its own, connects when it first has work and again when it was lost. Finished queries
 *             wait in `finished_` until the game thread collects them. `errorNumber` and
 *             `errorMessage` are the error of the last query given to a script, read by `mysql_errno`.
 */
class Connection {
public:
	Connection(int id, Settings settings);
	~Connection();
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;

	void start();
	std::unique_ptr<Job> run(std::unique_ptr<Job> job);
	void submit(std::unique_ptr<Job> job);
	void collect(std::vector<std::unique_ptr<Job>>& jobs);
	void stop();

	int id() const { return id_; }
	const Settings& settings() const { return settings_; }
	bool backslashEscapes() const { return backslash_.load(std::memory_order_relaxed); }
	bool connected() const { return connected_.load(std::memory_order_relaxed); }
	size_t pending() const;
	std::string tls() const;
	std::string charset() const;
	void setCharset(const std::string& charset);
	bool admit(size_t length, std::string& reason);

	uint64_t sent = 0;
	uint64_t done = 0;
	uint64_t failed = 0;
	uint64_t refused = 0;
	double totalTime = 0.0;
	double longest = 0.0;
	Clock::time_point refusalLogged;
	uint64_t refusalsUnlogged = 0;
	int errorNumber = 0;
	std::string errorMessage;

private:
	struct Worker {
		std::thread thread;
		MYSQL* mysql = nullptr;
		bool connected = false;
		bool ordered = false;
		Clock::time_point lastUsed;
		Clock::time_point retryAt;
		int failures = 0;
		unsigned long maxPacket = 1048576;
		uint64_t charsetVersion = 0;
		std::unordered_map<uint64_t, MYSQL_STMT*> statements;
	};

	void work(Worker& worker);
	void execute(Worker& worker, Job& job);
	bool runText(Worker& worker, const std::string& query, Result& result);
	void runSteps(Worker& worker, Job& job, Result& result);
	bool ensure(Worker& worker, Result& result);
	bool open(Worker& worker, Result& result);
	bool failOpen(Worker& worker, Result& result);
	void close(Worker& worker);
	void fail(Worker& worker, Result& result);
	void failMemory(Worker& worker, Job& job);
	void noteEscapes(Worker& worker);
	bool latin1() const;
	MYSQL_STMT* prepared(Worker& worker, uint64_t key, const std::string& sql, size_t values, Result& result);
	void dropStatement(Worker& worker, uint64_t key);
	bool runStatement(Worker& worker, uint64_t key, const std::string& sql, Rows& rows, bool batch, Result& result);
	bool executeRow(Worker& worker, MYSQL_STMT* statement, Rows& rows, uint32_t row, Result& result);
	bool executeBatch(Worker& worker, MYSQL_STMT* statement, Rows& rows, Result& result);
	bool fetchSets(Worker& worker, MYSQL_STMT* statement, Result& result);
	void failStatement(Worker& worker, MYSQL_STMT* statement, Result& result);

	int id_;
	Settings settings_;
	Worker ordered_;
	std::vector<std::unique_ptr<Worker>> pool_;
	mutable std::mutex mutex_;
	std::condition_variable orderedWake_;
	std::condition_variable poolWake_;
	std::condition_variable finishedWake_;
	std::deque<std::unique_ptr<Job>> orderedQueue_;
	std::deque<std::unique_ptr<Job>> poolQueue_;
	std::vector<std::unique_ptr<Job>> finished_;
	std::vector<std::unique_ptr<Job>> waited_;
	size_t running_ = 0;
	bool stopping_ = false;
	bool started_ = false;
	std::atomic<bool> backslash_{ true };
	std::atomic<bool> connected_{ false };
	std::atomic<uint64_t> charsetVersion_{ 0 };
	std::string charset_;
	int lastError_ = 0;
	std::string lastMessage_;
	std::string tls_;
	std::deque<Clock::time_point> recent_;
};

/**
 * @brief      Whether a connection waiting for work has nothing to read, neither an error of the
 *             server nor the end of the connection. It takes no trip to the server.
 */
bool quiet(MYSQL* mysql);

/**
 * @brief      Have the system knock on an idle connection each minute, so no firewall forgets it and
 *             a dead one is known in a minute and a half.
 */
void keepAlive(MYSQL* mysql);

/**
 * @brief      A query being written, whole or a piece at a time, and the quote it leaves open, looked
 *             for as far as `read`.
 */
struct Builder {
	int connection = 0;
	std::string text;
	size_t read = 0;
	char quote = 0;

	bool quoted();
	void cut(size_t size);
};

/**
 * @brief      A prepared statement of a script: its connection, the key the connection keeps it by,
 *             its text with a `?` for each value, and the type of each value.
 */
struct PreparedStatement {
	int connection = 0;
	uint64_t key = 0;
	std::string sql;
	std::string types;
};

/**
 * @brief      Rows of values a script gathers for one prepared statement before sending them.
 */
struct Batch {
	int statement = 0;
	Rows rows;
};

/**
 * @brief      Queries and statements a script gathers to run together, all or none.
 */
struct Transaction {
	int connection = 0;
	std::vector<Step> steps;
};

/**
 * @brief      A variable of a script an ORM reads and writes: the column it maps to, `i` an integer,
 *             `f` a float or `s` a string with its size, and its address in the script.
 */
struct OrmVariable {
	std::string name;
	char type = 'i';
	cell address = 0;
	cell size = 0;
};

/**
 * @brief      A table row mapped to variables of a script, as the ORM natives see it: its
 *             connection, the table, the variables, the key variable, and the error of its last query.
 */
struct Orm {
	int connection = 0;
	std::string table;
	std::vector<OrmVariable> variables;
	OrmVariable key;
	bool hasKey = false;
	cell error = 1;
};

/**
 * @brief      What a public reads: the answer it was called with, and over it the saved caches made
 *             active since, the last one on top.
 */
struct Reading {
	std::shared_ptr<Result> answer;
	std::vector<std::pair<int, std::shared_ptr<Result>>> caches;

	const std::shared_ptr<Result>& active() const { return caches.empty() ? answer : caches.back().second; }
	void activate(int cache, const std::shared_ptr<Result>& result);
	void forget(int cache);
};

/**
 * @brief      What the component keeps for a script: what it reads outside publics and in each one
 *             that runs, the saved caches, and the queries, statements, batches, transactions and ORMs
 *             it made. `manyCaches` is how many saved caches the log tells next.
 */
struct Script {
	AMX* amx = nullptr;
	uint64_t serial = 0;
	std::vector<Reading> readings = std::vector<Reading>(1);
	std::unordered_map<int, std::shared_ptr<Result>> caches;
	size_t manyCaches = 1000;
	std::unordered_map<int, Builder> builders;
	std::unordered_map<int, PreparedStatement> statements;
	std::unordered_map<int, Batch> batches;
	std::unordered_map<int, Transaction> transactions;
	std::unordered_map<int, Orm> orms;
	int nextCache = 1;
	int nextBuilder = 1;
	int nextStatement = 1;
	int nextBatch = 1;
	int nextTransaction = 1;
	int nextOrm = 1;
	std::unordered_set<std::string> missing;
};

enum class PasswordWork {
	Argon2,
	Bcrypt,
	Verify
};

/**
 * @brief      A password to hash or verify on a thread of its own: the script that asked, the public
 *             to call, the costs of the hash, and what came back, the hash, whether it matched, or the
 *             error.
 */
struct PasswordJob {
	PasswordWork work = PasswordWork::Argon2;
	AMX* amx = nullptr;
	uint64_t owner = 0;
	std::string password;
	std::string hash;
	Callback callback;
	uint32_t memory = 0;
	uint32_t iterations = 0;
	uint32_t parallelism = 0;
	uint32_t cost = 0;
	bool match = false;
	std::string error;
};

/**
 * @brief      The threads that hash and verify passwords, up to four, started with the first password.
 *             Finished work waits in `finished_` until the game thread collects it.
 */
class Passwords {
public:
	Passwords() = default;
	~Passwords();
	Passwords(const Passwords&) = delete;
	Passwords& operator=(const Passwords&) = delete;

	void submit(std::unique_ptr<PasswordJob> job);
	void collect(std::vector<std::unique_ptr<PasswordJob>>& jobs);
	void stop();

private:
	void work();

	std::vector<std::thread> threads_;
	std::mutex mutex_;
	std::condition_variable wake_;
	std::deque<std::unique_ptr<PasswordJob>> queue_;
	std::vector<std::unique_ptr<PasswordJob>> finished_;
	bool stopping_ = false;
};

/**
 * @brief      The state of the component: the server it runs in (`core` and `pawn` as an open.mp
 *             component, `logprintf` as a legacy plugin), the connections and the scripts that opened
 *             them, the scripts, the option sets of `mysql_init_options`, the global options, the log
 *             level and the default password costs.
 */
struct State {
	ICore* core = nullptr;
	IPawnComponent* pawn = nullptr;
	void (*logprintf)(const char* format, ...) = nullptr;
	std::vector<std::unique_ptr<Connection>> connections;
	std::vector<std::vector<AMX*>> owners;
	std::unordered_map<AMX*, Script> scripts;
	AMX* lastAmx = nullptr;
	Script* lastScript = nullptr;
	uint64_t serial = 0;
	uint64_t statementSerial = 0;
	std::unordered_map<int, Settings> options;
	int nextOptions = 1;
	int logLevel = LogError | LogWarning | LogInfo;
	bool duplicateConnections = false;
	bool duplicateWarning = true;
	uint32_t argon2Memory = 19456;
	uint32_t argon2Iterations = 2;
	uint32_t argon2Parallelism = 1;
	uint32_t bcryptCost = 12;
	Passwords passwords;
};

State& state();
Script* scriptOf(AMX* amx);
void loadScript(AMX* amx);
void forgetScript(AMX* amx);
void tick();
void shutdown();
bool findPublic(AMX* amx, const char* name, int& index);
Connection* connectionOf(cell handle);
Result* currentResult(AMX* amx);
ResultSet* currentSet(AMX* amx);
int saveCache(Script& script, const std::shared_ptr<Result>& result);
void log(int level, const char* format, ...);
void report(Connection& connection, Job& job);
void reportRefusal(Connection& connection, const std::string& reason);
void callError(Script& script, int connection, const Result& result, const std::string& callback);
bool captureCallback(AMX* amx, const cell* params, int name, int format, int first, Callback& callback, int& next, std::string& error);
bool knownCharset(const std::string& charset);
void callPublic(Script& script, const Callback& callback, const std::string* lastText, const cell* lastValue);
void applyOrm(Script& script, Job& job);

int openConnection(AMX* amx, Settings settings);
bool closeConnection(int id);
bool leaveConnection(AMX* amx, int id);
void dispatch(std::vector<std::unique_ptr<Job>>& jobs);
void dispatchPasswords(std::vector<std::unique_ptr<PasswordJob>>& jobs);
void closeAll();

bool readString(AMX* amx, cell address, std::string& output);
int writeString(AMX* amx, cell address, std::string_view text, cell size);
cell* addressOf(AMX* amx, cell address);
bool formatQuery(AMX* amx, const cell* params, int format, int first, bool backslash, Builder& query, std::string& error, bool literal = true);
bool parseStatement(std::string_view pattern, std::string& sql, std::string& types, std::string& error);
void appendEscaped(std::string& output, std::string_view text, bool backslash);
void appendJson(std::string& output, std::string_view text);
bool readSettingsFile(const std::string& path, Settings& settings, std::string& error);
bool setSetting(Settings& settings, std::string_view name, std::string_view value, std::string& error);
bool safeCharset(const std::string& charset);
bool splitQueries(std::string_view text, std::vector<std::string>& queries);
std::string_view withoutMark(std::string_view text);
size_t roomOf(AMX* amx, cell address);

JsonCell* jsonOf(ResultSet& set, uint32_t row, uint32_t column);
std::string_view latin1ToUtf8(std::string_view text, std::string& buffer);
std::string_view utf8ToLatin1(std::string_view text, std::string& buffer);

void registerNatives(AMX* amx);

}
