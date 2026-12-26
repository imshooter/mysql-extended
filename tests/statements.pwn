#include <open.mp>
#include <mysql>
#include "test.inc"

static const gTests[][MAX_TEST_NAME] = {
    "RunsOnce",
    "SelectsWithValues",
    "ReadsLongCells",
    "ExecutesLater",
    "SendsBatches",
    "UpdatesInBatches",
    "CopiesValuesAtOnce",
    "SplitsWhatDoesNotFit",
    "SplitBatchIsAllOrNothing",
    "FailedBatchCallsOnQueryError",
    "EmptyBatchCallsBack",
    "WritesJSON",
    "WritesJSONInsideQuotes",
    "RefusesWrongValues",
    "ReportsBadStatements",
    "ClosesStatements",
    "PreparesAgainAfterReconnect",
    "KeepsBatchesApart"
};

/**
 * Prepared statements and batches, with the open.mp names of `<mysql>`. The tests make the table
 * mysql_statements_test and drop it when they end. A batch larger than max_allowed_packet of the
 * server is split, and the tests pass either way.
 */

static
    MySQL:gDatabase = MYSQL_INVALID_HANDLE,
    Statement:gInsert = MYSQL_INVALID_STATEMENT,
    Statement:gUpsert = MYSQL_INVALID_STATEMENT,
    gErrors
;

forward OnExecuted(context);
forward OnBatchFailed(context);
forward OnEmptyBatch(context);

public OnGameModeInit() {
    MySQL_SetGlobalOption(DUPLICATE_CONNECTIONS, true);
    gDatabase = Test_Connect();
    MySQL_Query(gDatabase, "DROP TABLE IF EXISTS mysql_statements_test", false);
    MySQL_Query(gDatabase, "CREATE TABLE mysql_statements_test (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(64) NOT NULL, amount INT NOT NULL, ratio FLOAT NULL, flags INT UNSIGNED NULL, doc JSON NULL, big TEXT NULL, UNIQUE KEY name (name)) DEFAULT CHARSET=utf8mb4", false);
    gInsert = MySQL_PrepareStatement(gDatabase, "INSERT INTO mysql_statements_test (name, amount, ratio) VALUES (%q, %i, %f)");
    gUpsert = MySQL_PrepareStatement(gDatabase, "INSERT INTO mysql_statements_test (name, amount) VALUES (%q, %i) ON DUPLICATE KEY UPDATE amount = VALUES(amount)");
    Test_Run(gTests);

    return 1;
}

public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle) {
    ++gErrors;

    if (strequal(callback, "OnBatchFailed")) {
        ASSERT_EQ(errorid, 1062);
        Test_Done();
    }

    return 1;
}

stock Count(const where[]) {
    MySQL_Query(gDatabase, "SELECT COUNT(*) AS total FROM mysql_statements_test WHERE %s", true, where);

    return CellInt(0, "total");
}

test RunsOnce() {
    ASSERT_NE(gInsert, MYSQL_INVALID_STATEMENT);
    ASSERT(MySQL_QueryStatement(gInsert, true, "alpha", 5, 1.5));
    ASSERT_EQ(MySQL_GetErrorNumber(gDatabase), 0);
    ASSERT_EQ(Cache_GetAffectedRows(), 1);
    ASSERT_GT(Cache_GetInsertID(), 0);
}

test SelectsWithValues() {
    new const
        Statement:select = MySQL_PrepareStatement(gDatabase, "SELECT name, amount, ratio, NULL AS nothing, %i + 1 AS next, %u AS big FROM mysql_statements_test WHERE name = %q")
    ;

    new
        text[16]
    ;

    ASSERT(MySQL_QueryStatement(select, true, 41, -1, "alpha"));
    ASSERT_EQ(Cache_CountRows(), 1);
    ASSERT_EQ(Cache_CountFields(), 6);
    ASSERT(Cache_GetValueName(0, "name", text));
    ASSERT_SAME(text, "alpha");
    ASSERT_EQ(CellInt(0, "amount"), 5);
    ASSERT_NEAR(CellFloat(0, "ratio"), 1.5, 0.0001);
    ASSERT(Test_IsNull(0, "nothing"));
    ASSERT_EQ(CellInt(0, "next"), 42);
    Cache_GetValueName(0, "big", text);
    ASSERT_SAME(text, "4294967295");
    ASSERT(MySQL_QueryStatement(select, true, 0, 0, "nobody"));
    ASSERT_EQ(Cache_CountRows(), 0);
    ASSERT(MySQL_CloseStatement(select));
}

test ReadsLongCells() {
    new const
        Statement:select = MySQL_PrepareStatement(gDatabase, "SELECT REPEAT(%q, %i) AS long_text")
    ;

    new
        text[400]
    ;

    ASSERT(MySQL_QueryStatement(select, true, "abc", 100));
    ASSERT(Cache_GetValueName(0, "long_text", text));
    ASSERT_EQ(strlen(text), 300);
    ASSERT_EQ(text[299], 'c');
    MySQL_CloseStatement(select);
}

test ExecutesLater() {
    Test_Async(3000);
    ASSERT(MySQL_ExecuteStatement(gInsert, "OnExecuted", "i", 7, "beta", 6, 2.5));
}

public OnExecuted(context) {
    ASSERT_EQ(context, 7);
    ASSERT_EQ(MySQL_GetErrorNumber(gDatabase), 0);
    ASSERT_EQ(Cache_GetAffectedRows(), 1);
    Test_Done();

    return 1;
}

test SendsBatches() {
    new const
        Batch:batch = MySQL_CreateBatch(gInsert)
    ;

    new
        name[32]
    ;

    for (new i; i != 2000; ++i) {
        format(name, sizeof (name), "row %i", i);
        ASSERT(MySQL_AddBatchRow(batch, name, i, float(i) / 2.0));
    }

    ASSERT_EQ(MySQL_GetBatchRows(batch), 2000);
    ASSERT(MySQL_QueryBatch(batch));
    ASSERT_EQ(Cache_GetAffectedRows(), 2000);
    ASSERT_EQ(MySQL_GetBatchRows(batch), -1);
    ASSERT_EQ(Count("name LIKE 'row %%'"), 2000);
    MySQL_Query(gDatabase, "SELECT SUM(amount) AS total, MAX(ratio) AS top FROM mysql_statements_test WHERE name LIKE 'row %'");
    ASSERT_EQ(CellInt(0, "total"), 1999000);
    ASSERT_NEAR(CellFloat(0, "top"), 999.5, 0.001);
}

test UpdatesInBatches() {
    new
        Batch:batch = MySQL_CreateBatch(gUpsert),
        name[32]
    ;

    for (new i; i != 100; ++i) {
        format(name, sizeof (name), "row %i", i);
        MySQL_AddBatchRow(batch, name, 1);
    }

    ASSERT(MySQL_QueryBatch(batch));
    MySQL_Query(gDatabase, "SELECT SUM(amount) AS total FROM mysql_statements_test WHERE name LIKE 'row %'");
    ASSERT_EQ(CellInt(0, "total"), 1999000 - 4950 + 100);
}

test CopiesValuesAtOnce() {
    new
        Batch:batch = MySQL_CreateBatch(gUpsert),
        name[32]
    ;

    for (new i; i != 300; ++i) {
        format(name, sizeof (name), "copy %i", i);
        MySQL_AddBatchRow(batch, name, i);
    }

    name = "changed afterwards";
    ASSERT(MySQL_QueryBatch(batch));
    ASSERT_EQ(Count("name LIKE 'copy %%'"), 300);
    MySQL_Query(gDatabase, "SELECT COUNT(DISTINCT amount) AS total FROM mysql_statements_test WHERE name LIKE 'copy %'");
    ASSERT_EQ(CellInt(0, "total"), 300);
}

test SplitsWhatDoesNotFit() {
    new const
        Statement:big = MySQL_PrepareStatement(gDatabase, "INSERT INTO mysql_statements_test (name, amount, big) VALUES (%q, %i, %q)")
    ;

    new
        Batch:batch = MySQL_CreateBatch(big),
        name[32],
        text[601]
    ;

    for (new i; i != 600; ++i) {
        text[i] = 'a' + i % 26;
    }

    for (new i; i != 3000; ++i) {
        format(name, sizeof (name), "big %i", i);
        MySQL_AddBatchRow(batch, name, i, text);
    }

    ASSERT(MySQL_QueryBatch(batch));
    ASSERT_EQ(Cache_GetAffectedRows(), 3000);
    ASSERT_EQ(Count("name LIKE 'big %%' AND LENGTH(big) = 600"), 3000);
    MySQL_CloseStatement(big);
}

test SplitBatchIsAllOrNothing() {
    new const
        Statement:big = MySQL_PrepareStatement(gDatabase, "INSERT INTO mysql_statements_test (name, amount, big) VALUES (%q, %i, %q)")
    ;

    new
        Batch:batch = MySQL_CreateBatch(big),
        name[32],
        text[601]
    ;

    for (new i; i != 600; ++i) {
        text[i] = 'z';
    }

    for (new i; i != 3000; ++i) {
        format(name, sizeof (name), "whole %i", i);
        MySQL_AddBatchRow(batch, name, i, text);
    }

    MySQL_AddBatchRow(batch, "whole 0", 0, text);
    gErrors = 0;
    ASSERT_EQ(MySQL_QueryBatch(batch), MYSQL_INVALID_CACHE);
    ASSERT_EQ(MySQL_GetErrorNumber(gDatabase), 1062);
    ASSERT_EQ(gErrors, 1);
    ASSERT_EQ(Count("name LIKE 'whole %%'"), 0);
    MySQL_CloseStatement(big);
}

test FailedBatchCallsOnQueryError() {
    new
        Batch:batch = MySQL_CreateBatch(gInsert)
    ;

    MySQL_AddBatchRow(batch, "alpha", 1, 1.0);
    Test_Async(3000);
    ASSERT(MySQL_ExecuteBatch(batch, "OnBatchFailed", "i", 9));
}

public OnBatchFailed(context) {
    Test_Fail(__line, "the public of a failed batch was called");

    return 1;
}

test EmptyBatchCallsBack() {
    Test_Async(3000);
    ASSERT(MySQL_ExecuteBatch(MySQL_CreateBatch(gInsert), "OnEmptyBatch", "i", 3));
}

public OnEmptyBatch(context) {
    ASSERT_EQ(context, 3);
    ASSERT_EQ(MySQL_GetErrorNumber(gDatabase), 0);
    ASSERT_EQ(Cache_GetAffectedRows(), 0);
    Test_Done();

    return 1;
}

test WritesJSON() {
    new
        text[64]
    ;

    new const
        written[] = "\"a\\\"b\\\\c\\n\\t\\u0027\"",
        said[] = "he said \"it's me\" \\ bye"
    ;

    MySQL_Format(gDatabase, text, sizeof (text), "%j", "a\"b\\c\n\t'");
    ASSERT_SAME(text, written);

    new const
        Statement:json = MySQL_PrepareStatement(gDatabase, "INSERT INTO mysql_statements_test (name, amount, doc) VALUES (%q, %i, %Q)"),
        Builder:doc = MySQL_CreateBuilder(gDatabase)
    ;

    MySQL_AppendBuilder(doc, "{%j: %j, %j: %i}", "say", said, "n", 3);
    ASSERT(MySQL_QueryStatement(json, true, "json", 1, doc));
    MySQL_ClearBuilder(doc);
    ASSERT_EQ(MySQL_GetBuilderLength(doc), 0);
    MySQL_DestroyBuilder(doc);

    ASSERT(MySQL_Query(gDatabase, "SELECT doc FROM mysql_statements_test WHERE name = 'json'"));
    ASSERT(Cache_GetJSONValue(0, "doc", "say", text));
    ASSERT_SAME(text, said);
    ASSERT_EQ(JSONInt(0, "doc", "n"), 3);
    MySQL_CloseStatement(json);
}

test WritesJSONInsideQuotes() {
    new const
        said[] = "it's \"me\" \\ bye\n"
    ;

    new
        text[32]
    ;

    ASSERT(MySQL_Query(gDatabase, "SELECT '{\"say\": %j, \"n\": %i}' AS doc", true, said, 3));
    ASSERT(Cache_GetJSONValue(0, "doc", "say", text));
    ASSERT_SAME(text, said);
    ASSERT_EQ(JSONInt(0, "doc", "n"), 3);

    new const
        Builder:query = MySQL_CreateBuilder(gDatabase, "SELECT '{")
    ;

    MySQL_AppendBuilder(query, "%j: %j, ", "first", said);
    MySQL_AppendBuilder(query, "%j: %j, ", "last", said);
    MySQL_TrimBuilder(query, 2);
    MySQL_AppendBuilder(query, "}' AS doc, %q AS name", said);
    ASSERT(MySQL_QueryBuilder(query));
    ASSERT(Cache_GetJSONValue(0, "doc", "last", text));
    ASSERT_SAME(text, said);
    ASSERT(Cache_GetValueName(0, "name", text));
    ASSERT_SAME(text, said);
}

test RefusesWrongValues() {
    new
        Batch:batch = MySQL_CreateBatch(gInsert)
    ;

    ASSERT_EQ(MySQL_QueryStatement(gInsert, true, "only a name"), MYSQL_INVALID_CACHE);
    ASSERT_FALSE(MySQL_AddBatchRow(batch, "two", 2));
    ASSERT_EQ(MySQL_GetBatchRows(batch), 0);
    ASSERT_FALSE(MySQL_ExecuteStatement(gInsert, "", "", "too", 1, 1.0, 4));
    ASSERT_EQ(MySQL_PrepareStatement(gDatabase, "SELECT %z"), MYSQL_INVALID_STATEMENT);
    ASSERT_EQ(MySQL_PrepareStatement(MYSQL_INVALID_HANDLE, "SELECT 1"), MYSQL_INVALID_STATEMENT);
    ASSERT(MySQL_DestroyBatch(batch));
    ASSERT_FALSE(MySQL_DestroyBatch(batch));
}

test ReportsBadStatements() {
    new const
        Statement:bad = MySQL_PrepareStatement(gDatabase, "SELEC nothing FROM %i")
    ;

    ASSERT_NE(bad, MYSQL_INVALID_STATEMENT);
    gErrors = 0;
    ASSERT_EQ(MySQL_QueryStatement(bad, true, 1), MYSQL_INVALID_CACHE);
    ASSERT_EQ(MySQL_GetErrorNumber(gDatabase), 1064);
    ASSERT_GE(gErrors, 1);

    new const
        Statement:own = MySQL_PrepareStatement(gDatabase, "SELECT ? + %i AS sum")
    ;

    ASSERT_EQ(MySQL_QueryStatement(own, true, 1), MYSQL_INVALID_CACHE);
    ASSERT_EQ(MySQL_GetErrorNumber(gDatabase), 2034);
    MySQL_CloseStatement(bad);
    MySQL_CloseStatement(own);
}

test ClosesStatements() {
    new const
        Statement:select = MySQL_PrepareStatement(gDatabase, "SELECT %i AS one"),
        Batch:batch = MySQL_CreateBatch(select)
    ;

    ASSERT(MySQL_QueryStatement(select, true, 1));
    ASSERT(MySQL_CloseStatement(select));
    ASSERT_EQ(MySQL_QueryStatement(select, true, 1), MYSQL_INVALID_CACHE);
    ASSERT_EQ(MySQL_GetBatchRows(batch), -1);
    ASSERT_FALSE(MySQL_CloseStatement(select));
}

test PreparesAgainAfterReconnect() {
    new const
        MySQL:other = Test_Connect(),
        Statement:select = MySQL_PrepareStatement(other, "SELECT %i * 2 AS twice, CONNECTION_ID() AS id")
    ;

    ASSERT(MySQL_QueryStatement(select, true, 4));
    ASSERT_EQ(CellInt(0, "twice"), 8);

    new const
        id = CellInt(0, "id")
    ;

    MySQL_Query(gDatabase, "KILL %i", false, id);
    MySQL_Query(gDatabase, "SELECT SLEEP(0.2)", false);
    ASSERT(MySQL_QueryStatement(select, true, 5));
    ASSERT_EQ(CellInt(0, "twice"), 10);
    ASSERT_NE(CellInt(0, "id"), id);
    ASSERT(MySQL_Close(other));
}

test KeepsBatchesApart() {
    new
        Batch:first = MySQL_CreateBatch(gUpsert),
        Batch:second = MySQL_CreateBatch(gUpsert)
    ;

    MySQL_AddBatchRow(first, "apart 1", 1);
    MySQL_AddBatchRow(second, "apart 2", 2);
    MySQL_AddBatchRow(first, "apart 3", 3);
    ASSERT_EQ(MySQL_GetBatchRows(first), 2);
    ASSERT_EQ(MySQL_GetBatchRows(second), 1);
    ASSERT(MySQL_QueryBatch(second));
    ASSERT_EQ(Count("name LIKE 'apart %%'"), 1);
    ASSERT(MySQL_QueryBatch(first));
    MySQL_Query(gDatabase, "SELECT SUM(amount) AS total FROM mysql_statements_test WHERE name LIKE 'apart %'");
    ASSERT_EQ(CellInt(0, "total"), 6);
}

public OnTestsFinished(tests, checks, fails) {
    MySQL_Query(gDatabase, "DROP TABLE IF EXISTS mysql_statements_test", false);
    MySQL_Close(gDatabase);

    return 1;
}

main() {}
