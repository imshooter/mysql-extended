#include <open.mp>
#include <mysql>
#include "test.inc"

static const gTests[][MAX_TEST_NAME] = {
    "Connects",
    "GivesDuplicatesOneHandle",
    "ReopensALostConnection",
    "ReadsCells",
    "ReadsByIndex",
    "TruncatesStrings",
    "MeasuresCells",
    "ReadsBits",
    "EscapesText",
    "FollowsTheEscapesOfTheSession",
    "KeepsLatin1",
    "RunsInOrder",
    "FailureCallsOnQueryError",
    "ErrorCallbackCallsBack",
    "TellsErrorsWithLittleMemory",
    "RunsInParallel",
    "PassesCallbackValues",
    "RefusesBadCallbacks",
    "SkipsCallsThatDoNotFit",
    "ReadsResultSets",
    "BuildsLongQueries",
    "JoinsBuiltQueries",
    "ReadsRows",
    "ReadsJSON",
    "ReadsLatin1JSON",
    "SavesCaches",
    "UsesSavedCaches",
    "ReturnsToTheCacheBefore",
    "QueryKeepsItsCache",
    "RunsInsideCallbacks",
    "FormatsIntoArrays",
    "FormatsLikePrintf",
    "FormatsHugeFloats",
    "PadsAndCutsText",
    "RefusesBadQueries",
    "KeepsQueriesWithoutValues",
    "SendsWithoutCallback",
    "ChangesCharset",
    "ReadsStatus",
    "ReadsFieldTypes",
    "TimesQueries",
    "RunsFiles",
    "RunsFilesLater",
    "RunsFilesOfOtherTools",
    "CloseRunsWhatWaits",
    "CountsQueries"
};

/**
 * Queries, the cache, callbacks, JSON cells, built queries and files, with the snake_case names. The tests
 * make the table mysql_queries_test and drop it when they end.
 */

static
    MySQL:gDatabase = MYSQL_INVALID_HANDLE,
    MySQL:gCaller = MYSQL_INVALID_HANDLE,
    gErrors,
    gLastError,
    gLastCallback[32],
    MySQL:gLastHandle,
    gAnswered,
    bool:gWrongCall,
    gLongText[16000],
    gRoom,
    gReference,
    Cache:gSaved = MYSQL_INVALID_CACHE
;

forward OnOrdered(step);
forward OnFailed(context);
forward @Queries_FailureChecked();
forward OnCalledAnyway(context);
forward OnTooLong(const text[]);
forward @Queries_TooLongChecked();
forward OnParallel(step);
forward OnValues(integer, decimal, Float:ratio, bool:flag, const text[], const list[], size, &reference);
forward OnBatch(rows);
forward OnSaved(context);
forward OnRunInside(context);
forward OnFileRan(context);

public OnGameModeInit() {
    mysql_global_options(DUPLICATE_CONNECTIONS, true);

    new const
        MySQLOpt:options = mysql_init_options(),
        MySQLOpt:caller = mysql_init_options()
    ;

    mysql_set_option(options, MULTI_STATEMENTS, true);
    mysql_set_option(options, POOL_SIZE, 2);
    gDatabase = Test_Connect(options);
    mysql_set_option(caller, ERROR_CALLBACK, true);
    gCaller = Test_Connect(caller);
    mysql_query(gDatabase, "DROP TABLE IF EXISTS mysql_queries_test", false);
    mysql_query(gDatabase, "CREATE TABLE mysql_queries_test (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(64) NOT NULL, amount INT NULL) DEFAULT CHARSET=utf8mb4", false);
    Test_Run(gTests);

    return 1;
}

public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle) {
    ++gErrors;
    gLastError = errorid;
    gLastHandle = handle;
    strcopy(gLastCallback, callback);

    return 1;
}

test Connects() {
    ASSERT_NE(gDatabase, MYSQL_INVALID_HANDLE);
    ASSERT(mysql_is_connected(gDatabase));
    ASSERT_EQ(mysql_errno(gDatabase), 0);
    ASSERT_EQ(mysql_connect(TEST_HOST, TEST_USER, TEST_PASSWORD, TEST_DATABASE, MySQLOpt:999), MYSQL_INVALID_HANDLE);
    ASSERT_FALSE(mysql_set_option(mysql_init_options(), POOL_SIZE, 99));
    ASSERT_FALSE(mysql_set_option(mysql_init_options(), CHARSET, "gbk"));
    ASSERT_EQ(mysql_errno(MySQL:99), -1);
}

test GivesDuplicatesOneHandle() {
    mysql_global_options(DUPLICATE_CONNECTIONS, false);

    new const
        MySQL:again = Test_Connect()
    ;

    ASSERT_EQ(again, gDatabase);
    mysql_global_options(DUPLICATE_CONNECTIONS, true);

    new const
        MySQL:other = Test_Connect()
    ;

    ASSERT_NE(other, gDatabase);
    ASSERT(mysql_close(other));
}

test ReopensALostConnection() {
    new const
        MySQL:other = Test_Connect()
    ;

    ASSERT(mysql_query(other, "SELECT CONNECTION_ID() AS id"));

    new const
        id = CellInt(0, "id")
    ;

    mysql_query_format(gDatabase, "KILL %i", false, id);
    mysql_query(gDatabase, "SELECT SLEEP(0.2)", false);
    ASSERT(mysql_query(other, "SELECT CONNECTION_ID() AS id"));
    ASSERT_NE(CellInt(0, "id"), id);
    ASSERT_EQ(mysql_errno(other), 0);
    ASSERT(mysql_close(other));
}

test ReadsCells() {
    new
        text[16],
        rows,
        number = 7,
        Float:ratio
    ;

    ASSERT(mysql_query_format(gDatabase, "SELECT %i + %i AS sum, 'text' AS word, NULL AS nothing, %f AS half, %.2f AS fixed", true, 1, 2, 1.5, 2.345));
    ASSERT_EQ(mysql_errno(gDatabase), 0);
    ASSERT(cache_get_row_count(rows));
    ASSERT_EQ(rows, 1);
    ASSERT_EQ(cache_num_fields(), 5);
    ASSERT_EQ(CellInt(0, "sum"), 3);
    ASSERT(cache_get_value_name(0, "word", text));
    ASSERT_SAME(text, "text");
    ASSERT(Test_IsNull(0, "nothing"));
    ASSERT_FALSE(Test_IsNull(0, "word"));
    ASSERT(cache_get_value_name(0, "nothing", text));
    ASSERT_SAME(text, "NULL");
    ASSERT_FALSE(cache_get_value_name_int(0, "nothing", number));
    ASSERT_EQ(number, 7);
    ASSERT(cache_get_value_name_float(0, "half", ratio));
    ASSERT_NEAR(ratio, 1.5, 0.0001);
    cache_get_value_name(0, "fixed", text);
    ASSERT_SAME(text, "2.35");
    cache_get_field_name(1, text);
    ASSERT_SAME(text, "word");
    ASSERT_EQ(cache_get_field_index("WORD"), 1);
    ASSERT_EQ(cache_get_field_index("missing"), -1);
    ASSERT_FALSE(cache_get_value_name_int(0, "missing", number));
    ASSERT_FALSE(cache_get_value_name_int(1, "sum", number));
}

test ReadsByIndex() {
    new
        text[16],
        number,
        Float:ratio,
        bool:flag,
        bool:empty
    ;

    ASSERT(mysql_query(gDatabase, "SELECT 'name' AS word, 42 AS answer, 0.25 AS quarter, 'true' AS yes, NULL AS nothing"));
    ASSERT(cache_get_value_index(0, 0, text));
    ASSERT_SAME(text, "name");
    ASSERT(cache_get_value_index_int(0, 1, number));
    ASSERT_EQ(number, 42);
    ASSERT(cache_get_value_index_float(0, 2, ratio));
    ASSERT_NEAR(ratio, 0.25, 0.0001);
    ASSERT(cache_get_value_index_bool(0, 3, flag));
    ASSERT(flag);
    ASSERT(cache_is_value_index_null(0, 4, empty));
    ASSERT(empty);
    ASSERT_FALSE(cache_get_value_index(0, 5, text));
    number = 0;
    cache_get_value(0, "word", text);
    ASSERT_SAME(text, "name");
    cache_get_value_int(0, 1, number);
    ASSERT_EQ(number, 42);
    cache_get_value_int(0, "answer", number);
    ASSERT_EQ(number, 42);
    cache_get_value_float(0, "quarter", ratio);
    ASSERT_NEAR(ratio, 0.25, 0.0001);
    cache_get_value_bool(0, 3, flag);
    ASSERT(flag);
    cache_is_value_null(0, "nothing", empty);
    ASSERT(empty);
}

test TruncatesStrings() {
    new
        text[4]
    ;

    ASSERT(mysql_query(gDatabase, "SELECT 'abcdef' AS word"));
    ASSERT(cache_get_value_name(0, "word", text));
    ASSERT_SAME(text, "abc");
}

test MeasuresCells() {
    ASSERT(mysql_query(gDatabase, "SELECT 'abc' AS word, '' AS nothing, NULL AS none, 1234 AS number"));
    ASSERT_EQ(cache_get_value_name_length(0, "word"), 3);
    ASSERT_EQ(cache_get_value_index_length(0, 1), 0);
    ASSERT_EQ(cache_get_value_length(0, "none"), -1);
    ASSERT_EQ(cache_get_value_length(0, 3), 4);
    ASSERT_EQ(cache_get_value_name_length(0, "missing"), -1);
    ASSERT_EQ(cache_get_value_index_length(1, 0), -1);
}

test ReadsBits() {
    new
        bool:flag
    ;

    mysql_query(gDatabase, "CREATE TEMPORARY TABLE mysql_bits_test (small BIT(1), large BIT(10), none BIT(8) NULL)", false);
    mysql_query(gDatabase, "INSERT INTO mysql_bits_test VALUES (b'1', b'1100000001', NULL)", false);

    new const
        Statement:statement = mysql_stmt_prepare(gDatabase, "SELECT * FROM mysql_bits_test")
    ;

    ASSERT(mysql_query(gDatabase, "SELECT * FROM mysql_bits_test"));
    ASSERT_EQ(CellInt(0, "small"), 1);
    ASSERT_EQ(CellInt(0, "large"), 769);
    ASSERT(cache_get_value_name_bool(0, "small", flag));
    ASSERT(flag);
    ASSERT(cache_is_value_name_null(0, "none", flag));
    ASSERT(flag);
    ASSERT(mysql_stmt_query(statement, true));
    ASSERT_EQ(CellInt(0, "small"), 1);
    ASSERT_EQ(CellInt(0, "large"), 769);
    mysql_stmt_close(statement);
    mysql_query(gDatabase, "DROP TEMPORARY TABLE mysql_bits_test", false);
}

test EscapesText() {
    new const
        name[] = "O'Brien \"%d\" back\\slash"
    ;

    new
        stored[64],
        escaped[64],
        tiny[4]
    ;

    ASSERT(mysql_query_format(gDatabase, "INSERT INTO mysql_queries_test (name, amount) VALUES ('%e', 1)", true, name));
    ASSERT_GT(cache_insert_id(), 0);
    ASSERT_EQ(cache_affected_rows(), 1);
    ASSERT(mysql_query_format(gDatabase, "SELECT name FROM mysql_queries_test WHERE name = %q", true, name));
    ASSERT_EQ(cache_num_rows(), 1);
    cache_get_value_name(0, "name", stored);
    ASSERT_SAME(stored, name);
    ASSERT_EQ(mysql_escape_string("it's", escaped, sizeof (escaped), gDatabase), 5);
    ASSERT_SAME(escaped, "it\\'s");
    ASSERT_EQ(mysql_escape_string("it's", tiny, sizeof (tiny), gDatabase), -1);
    ASSERT_EQ(mysql_escape_string("it's", escaped, sizeof (escaped), MySQL:99), -1);
}

test FollowsTheEscapesOfTheSession() {
    new const
        name[] = "it's \\ here",
        MySQL:other = Test_Connect()
    ;

    new
        text[32]
    ;

    mysql_query(other, "SET SESSION sql_mode = CONCAT(@@SESSION.sql_mode, ',NO_BACKSLASH_ESCAPES')", false);
    mysql_format(other, text, sizeof (text), "%e", name);
    ASSERT_SAME(text, "it''s \\ here");
    ASSERT(mysql_query_format(other, "SELECT %q AS name", true, name));
    ASSERT(cache_get_value_name(0, "name", text));
    ASSERT_SAME(text, name);
    mysql_query(other, "SET SESSION sql_mode = ''", false);
    mysql_format(other, text, sizeof (text), "%e", name);
    ASSERT_SAME(text, "it\\'s \\\\ here");
    mysql_close(other);
}

test KeepsLatin1() {
    new const
        name[] = "a\xE7;\xE3;\x80;b"
    ;

    new
        stored[16]
    ;

    ASSERT(mysql_query_format(gDatabase, "INSERT INTO mysql_queries_test (name) VALUES (%q)", true, name));
    ASSERT(mysql_query_format(gDatabase, "SELECT name, CHAR_LENGTH(name) AS characters FROM mysql_queries_test WHERE id = %i", true, cache_insert_id()));
    cache_get_value_name(0, "name", stored);
    ASSERT_SAME(stored, name);
    ASSERT_EQ(CellInt(0, "characters"), 5);
}

test RunsInOrder() {
    Test_Async(3000);
    ASSERT(mysql_tquery_format(gDatabase, "SELECT SLEEP(%f)", "OnOrdered", "i", 1, 0.2));
    ASSERT(mysql_tquery(gDatabase, "SELECT 2", "OnOrdered", "i", 2));
    ASSERT(mysql_tquery(gDatabase, "SELECT 3", "OnOrdered", "d", 3));
}

public OnOrdered(step) {
    ASSERT_EQ(mysql_errno(gDatabase), 0);
    ASSERT_EQ(cache_get_errno(), 0);
    Test_Log(step);

    if (step == 3) {
        ASSERT_LOG({1, 2, 3});
        Test_Done();
    }

    return 1;
}

test FailureCallsOnQueryError() {
    gErrors = 0;
    gWrongCall = false;
    Test_Async(3000);
    ASSERT(mysql_tquery(gDatabase, "SELEKT 1", "OnFailed", "i", 7));
    SetTimer("@Queries_FailureChecked", 500, false);
}

public OnFailed(context) {
    gWrongCall = true;

    return 1;
}

public @Queries_FailureChecked() {
    ASSERT_FALSE(gWrongCall);
    ASSERT_EQ(gErrors, 1);
    ASSERT_EQ(gLastError, 1064);
    ASSERT_SAME(gLastCallback, "OnFailed");
    ASSERT_EQ(gLastHandle, gDatabase);
    ASSERT_EQ(mysql_errno(gDatabase), 1064);
    Test_Done();

    return 1;
}

test ErrorCallbackCallsBack() {
    gErrors = 0;
    Test_Async(3000);
    ASSERT(mysql_tquery(gCaller, "SELEKT 1", "OnCalledAnyway", "i", 8));
}

public OnCalledAnyway(context) {
    new
        error[128]
    ;

    ASSERT_EQ(context, 8);
    ASSERT_EQ(gErrors, 1);
    ASSERT_EQ(mysql_errno(gCaller), 1064);
    ASSERT(mysql_error(error, sizeof (error), gCaller));
    ASSERT_NE(error[0], EOS);
    ASSERT_EQ(cache_num_rows(), 0);
    ASSERT_EQ(cache_get_errno(), 1064);
    Test_Done();

    return 1;
}

test TellsErrorsWithLittleMemory() {
    gErrors = 0;
    gLastHandle = MYSQL_INVALID_HANDLE;
    format(gLongText, sizeof (gLongText), "SELEKT ");

    for (new i = strlen(gLongText); i != 1500; ++i) {
        gLongText[i] = 'x';
    }

    FailWithLittleMemory();
    ASSERT_EQ(gErrors, 1);
    ASSERT_EQ(gLastError, 1064);
    ASSERT_EQ(gLastHandle, gDatabase);
    ASSERT_SAME(gLastCallback, "");
}

FailWithLittleMemory() {
    new
        room[256]
    ;

    room[0] = heapspace();

    if (room[0] > 4000) {
        FailWithLittleMemory();
        return;
    }

    mysql_query(gDatabase, gLongText);
}

test RunsInParallel() {
    gAnswered = 0;
    Test_Async(3000);
    ASSERT(mysql_pquery(gDatabase, "SELECT SLEEP(0.3)", "OnParallel", "i", 1));
    ASSERT(mysql_pquery(gDatabase, "SELECT 2", "OnParallel", "i", 2));
}

public OnParallel(step) {
    Test_Log(step);

    if (++gAnswered == 2) {
        ASSERT_LOG({2, 1});
        Test_Done();
    }

    return 1;
}

test PassesCallbackValues() {
    new
        list[3] = { 10, 20, 30 }
    ;

    gReference = 1;
    Test_Async(3000);
    ASSERT(mysql_tquery(gDatabase, "SELECT 1", "OnValues", "difbsadr", 5, -3, 1.5, true, "some text", list, 3, gReference));
}

public OnValues(integer, decimal, Float:ratio, bool:flag, const text[], const list[], size, &reference) {
    ASSERT_EQ(integer, 5);
    ASSERT_EQ(decimal, -3);
    ASSERT_NEAR(ratio, 1.5, 0.0001);
    ASSERT(flag);
    ASSERT_SAME(text, "some text");
    ASSERT_EQ(size, 3);
    ASSERT_EQ(list[0] + list[1] + list[2], 60);
    ASSERT_EQ(reference, 1);
    reference = 99;
    ASSERT_EQ(gReference, 99);
    Test_Done();

    return 1;
}

test RefusesBadCallbacks() {
    new
        list[2]
    ;

    ASSERT_FALSE(mysql_tquery(gDatabase, "SELECT 1", "NoSuchPublic"));
    ASSERT_FALSE(mysql_tquery(gDatabase, "SELECT 1", "OnOrdered", "dd", 1));
    ASSERT_FALSE(mysql_tquery(gDatabase, "SELECT 1", "OnValues", "a", list));
    ASSERT_FALSE(mysql_tquery(gDatabase, "SELECT 1", "OnValues", "as", list, "text"));
    ASSERT_FALSE(mysql_tquery(gDatabase, "SELECT 1", "OnOrdered", "z", 1));
}

test SkipsCallsThatDoNotFit() {
    for (new i; i != sizeof (gLongText) - 1; ++i) {
        gLongText[i] = 'x';
    }

    gWrongCall = false;
    gRoom = 0;
    Test_Async(3000);
    SetTimer("@Queries_TooLongChecked", 0, false);
}

public OnTooLong(const text[]) {
    gWrongCall = true;

    return 1;
}

public @Queries_TooLongChecked() {
    new const
        room = heapspace()
    ;

    if (gRoom == 0) {
        gRoom = room;
        ASSERT(mysql_tquery(gDatabase, "SELECT 1", "OnTooLong", "s", gLongText));
        SetTimer("@Queries_TooLongChecked", 200, false);
        return 1;
    }

    ASSERT_FALSE(gWrongCall);
    ASSERT_EQ(room, gRoom);
    Test_Done();

    return 1;
}

test ReadsResultSets() {
    new
        results
    ;

    ASSERT(mysql_query(gDatabase, "SELECT 1 AS a; SELECT 2 AS b, 3 AS c"));
    ASSERT(cache_get_result_count(results));
    ASSERT_EQ(results, 2);
    ASSERT_EQ(CellInt(0, "a"), 1);
    ASSERT(cache_set_result(1));
    ASSERT_EQ(cache_num_fields(), 2);
    ASSERT_EQ(CellInt(0, "b"), 2);
    ASSERT_EQ(CellInt(0, "c"), 3);
    ASSERT_FALSE(cache_set_result(2));
}

test BuildsLongQueries() {
    new const
        Builder:builder = mysql_builder_create(gDatabase, "INSERT INTO mysql_queries_test (name, amount) VALUES ")
    ;

    ASSERT_NE(builder, MYSQL_INVALID_BUILDER);

    for (new i; i != 2000; ++i) {
        mysql_builder_append(builder, "('row %i it''s', %i), ", i, i);
    }

    ASSERT(mysql_builder_trim(builder, 2));
    ASSERT_GT(mysql_builder_length(builder), 30000);
    Test_Async(5000);
    ASSERT(mysql_builder_tquery(builder, "OnBatch", "i", 2000));
    ASSERT_EQ(mysql_builder_length(builder), -1);
}

public OnBatch(rows) {
    ASSERT_EQ(mysql_errno(gDatabase), 0);
    ASSERT_EQ(cache_affected_rows(), rows);
    Test_Done();

    return 1;
}

test JoinsBuiltQueries() {
    new const
        Builder:rows = mysql_builder_create(gDatabase, "SELECT 1 AS a"),
        Builder:whole = mysql_builder_create(gDatabase)
    ;

    mysql_builder_append(rows, " UNION ALL SELECT %i", 2);
    ASSERT(mysql_builder_append(whole, "SELECT SUM(a) AS total FROM (%Q) AS joined", rows));
    ASSERT(mysql_builder_destroy(rows));
    ASSERT_FALSE(mysql_builder_append(whole, " %Q", rows));
    ASSERT(mysql_builder_query(whole));
    ASSERT_EQ(CellInt(0, "total"), 3);
}

test ReadsRows() {
    new
        uuid[16],
        slot,
        Float:price,
        bool:flag,
        name[8]
    ;

    ASSERT(mysql_query(gDatabase, "SELECT 'uuid-1' AS uuid, 7 AS slot, 2.5 AS price, 1 AS flag, 'skip' AS skipped, 'named' AS name"));
    ASSERT_EQ(cache_get_row(0, "s[16] i f b - s[8]", uuid, slot, price, flag, name), 5);
    ASSERT_SAME(uuid, "uuid-1");
    ASSERT_EQ(slot, 7);
    ASSERT_NEAR(price, 2.5, 0.0001);
    ASSERT(flag);
    ASSERT_SAME(name, "named");
}

test ReadsJSON() {
    new
        text[32],
        number,
        Float:ratio,
        bool:flag
    ;

    ASSERT(mysql_query(gDatabase, "SELECT '{\"name\":\"Bag\",\"amount\":3,\"price\":1.5,\"ok\":true,\"pos\":[1,2,3],\"inner\":{\"x\":9}}' AS data, 'not json' AS plain"));
    ASSERT_EQ(cache_get_json_type(0, "data"), MYSQL_JSON_OBJECT);
    ASSERT_EQ(cache_get_json_count(0, "data"), 6);
    ASSERT(cache_get_json_key(0, "data", 0, text));
    ASSERT_SAME(text, "name");
    ASSERT(cache_get_json_key(0, "data", 5, text));
    ASSERT_SAME(text, "inner");
    ASSERT_FALSE(cache_get_json_key(0, "data", 6, text));
    ASSERT(cache_get_json_value(0, "data", "name", text));
    ASSERT_SAME(text, "Bag");
    ASSERT_EQ(JSONInt(0, "data", "amount"), 3);
    ASSERT_NEAR(JSONFloat(0, "data", "price"), 1.5, 0.0001);
    ASSERT(JSONBool(0, "data", "ok"));
    ASSERT_EQ(cache_get_json_type(0, "data", "pos"), MYSQL_JSON_ARRAY);
    ASSERT_EQ(cache_get_json_count(0, "data", "pos"), 3);
    ASSERT_EQ(JSONInt(0, "data", "/pos/1"), 2);
    ASSERT_EQ(JSONInt(0, "data", "/inner/x"), 9);
    ASSERT(cache_get_json_value(0, "data", "inner", text));
    ASSERT_SAME(text, "{\"x\":9}");
    ASSERT_EQ(cache_get_json_type(0, "data", "missing"), MYSQL_JSON_NONE);
    ASSERT_EQ(cache_get_json_type(0, "plain"), MYSQL_JSON_NONE);
    number = 7;
    ASSERT_FALSE(cache_get_json_int(0, "data", "missing", number));
    ASSERT_EQ(number, 7);
    ratio = 2.5;
    ASSERT_FALSE(cache_get_json_float(0, "data", "missing", ratio));
    ASSERT_NEAR(ratio, 2.5, 0.0001);
    flag = true;
    ASSERT_FALSE(cache_get_json_bool(0, "data", "missing", flag));
    ASSERT(flag);
    ASSERT(cache_get_json_int(0, "data", "amount", number));
    ASSERT_EQ(number, 3);
}

test ReadsLatin1JSON() {
    new const
        name[] = "a\xE7;\xE3;\x80;b",
        key[] = "ma\xE7;\xE3;",
        json[] = "{\"ma\xE7;\xE3;\":\"a\xE7;\xE3;\x80;b\",\"escaped\":\"\\u00e7\\u20ac\"}"
    ;

    new
        text[64]
    ;

    ASSERT(mysql_query_format(gDatabase, "SELECT %q AS data", true, json));
    ASSERT(cache_get_json_value(0, "data", key, text));
    ASSERT_SAME(text, name);
    ASSERT(cache_get_json_value(0, "data", "escaped", text));
    ASSERT_SAME(text, "\xE7;\x80;");
    ASSERT(cache_get_json_key(0, "data", 0, text));
    ASSERT_SAME(text, key);

    mysql_query(gDatabase, "CREATE TEMPORARY TABLE mysql_json_test (data JSON NOT NULL) DEFAULT CHARSET = utf8mb4", false);
    mysql_query_format(gDatabase, "INSERT INTO mysql_json_test VALUES (JSON_OBJECT('name', %q, 'flag', TRUE, 'x', %f))", false, name, 1.5);
    ASSERT(mysql_query(gDatabase, "SELECT data, CHAR_LENGTH(JSON_VALUE(data, '$.name')) AS characters FROM mysql_json_test"));
    ASSERT_EQ(CellInt(0, "characters"), 5);
    ASSERT(cache_get_json_value(0, "data", "name", text));
    ASSERT_SAME(text, name);
    ASSERT(JSONBool(0, "data", "flag"));
    ASSERT_NEAR(JSONFloat(0, "data", "x"), 1.5, 0.0001);
    mysql_query(gDatabase, "DROP TEMPORARY TABLE mysql_json_test", false);
}

test SavesCaches() {
    Test_Async(3000);
    ASSERT(mysql_tquery(gDatabase, "SELECT 41 + 1 AS answer", "OnSaved", "i", 0));
}

public OnSaved(context) {
    gSaved = cache_save();
    ASSERT_NE(gSaved, MYSQL_INVALID_CACHE);

    new const
        Cache:second = cache_save()
    ;

    ASSERT_NE(second, gSaved);
    ASSERT(cache_delete(second));
    ASSERT(cache_is_valid(gSaved));
    ASSERT_EQ(CellInt(0, "answer"), 42);
    Test_Done();

    return 1;
}

test UsesSavedCaches() {
    new const
        Cache:other = mysql_query(gDatabase, "SELECT 1 AS other")
    ;

    ASSERT_EQ(CellInt(0, "other"), 1);
    ASSERT(cache_set_active(gSaved));
    ASSERT_EQ(CellInt(0, "answer"), 42);
    ASSERT(cache_set_active(other));
    ASSERT_EQ(CellInt(0, "other"), 1);
    ASSERT(cache_delete(other));
    ASSERT_EQ(CellInt(0, "answer"), 42);
    ASSERT(cache_unset_active());
    ASSERT_FALSE(cache_is_any_active());
    ASSERT_EQ(cache_num_rows(), 0);
    ASSERT(cache_set_active(gSaved));
    ASSERT(cache_is_any_active());
    ASSERT(cache_delete(gSaved));
    ASSERT_FALSE(cache_is_any_active());
    ASSERT_FALSE(cache_is_valid(gSaved));
    ASSERT_FALSE(cache_set_active(gSaved));
    ASSERT_FALSE(cache_delete(gSaved));
}

test ReturnsToTheCacheBefore() {
    new const
        Cache:first = mysql_query(gDatabase, "SELECT 1 AS first"),
        Cache:second = mysql_query(gDatabase, "SELECT 2 AS second"),
        Cache:third = mysql_query(gDatabase, "SELECT 3 AS third")
    ;

    ASSERT(cache_delete(second));
    ASSERT_EQ(CellInt(0, "third"), 3);
    ASSERT(cache_delete(third));
    ASSERT_EQ(CellInt(0, "first"), 1);
    ASSERT(cache_delete(first));
}

test QueryKeepsItsCache() {
    new const
        Cache:kept = mysql_query(gDatabase, "SELECT 5 AS five")
    ;

    ASSERT_NE(kept, MYSQL_INVALID_CACHE);
    ASSERT_EQ(mysql_query(gDatabase, "SELECT 6 AS six", false), MYSQL_INVALID_CACHE);
    ASSERT_EQ(CellInt(0, "five"), 5);
    ASSERT_EQ(mysql_query(gDatabase, "SELECT * FROM no_such_table"), MYSQL_INVALID_CACHE);
    ASSERT_EQ(mysql_errno(gDatabase), 1146);
    ASSERT(cache_delete(kept));
}

test RunsInsideCallbacks() {
    Test_Async(3000);
    ASSERT(mysql_tquery(gDatabase, "SELECT 1 AS outside", "OnRunInside", "i", 0));
}

public OnRunInside(context) {
    ASSERT_EQ(CellInt(0, "outside"), 1);

    new const
        Cache:inside = mysql_query(gDatabase, "SELECT 5 AS five")
    ;

    ASSERT_EQ(CellInt(0, "five"), 5);
    cache_delete(inside);
    ASSERT_EQ(CellInt(0, "outside"), 1);
    Test_Done();

    return 1;
}

test FormatsIntoArrays() {
    new const
        word[] = "it's",
        expected[] = "SELECT 'it\\'s'"
    ;

    new
        query[32],
        tiny[8]
    ;

    new const
        length = mysql_format(gDatabase, query, sizeof (query), "SELECT %q", word),
        cut = mysql_format(gDatabase, tiny, sizeof (tiny), "SELECT %q", word)
    ;

    ASSERT_EQ(length, 14);
    ASSERT_SAME(query, expected);
    ASSERT_EQ(cut, 0);
    ASSERT_SAME(tiny, "");
}

test FormatsLikePrintf() {
    new
        query[160]
    ;

    mysql_format(gDatabase, query, sizeof (query), "%5d|%05d|%-4d|%x|%X|%o|%b|%u|%.3f|%e|%s|%%|%g", 42, 42, 7, 255, 255, 8, 5, -1, 1.0 / 3.0, "a'b", "a'b", 0.5);
    ASSERT_SAME(query, "   42|00042|7   |ff|FF|10|101|4294967295|0.333|a\\'b|a'b|%|0.5");
    mysql_format(gDatabase, query, sizeof (query), "%f %f %i %d", 1.5, 0.1, -7, 12);
    ASSERT_SAME(query, "1.5 0.1 -7 12");
}

test FormatsHugeFloats() {
    new
        query[96]
    ;

    ASSERT_EQ(mysql_format(gDatabase, query, sizeof (query), "%.30f", Float:0x7F7FFFFF), 70);
    ASSERT_SAME(query, "340282346638528859811704183484516925440.000000000000000000000000000000");
}

test PadsAndCutsText() {
    new const
        word[] = "abcde"
    ;

    new
        query[64]
    ;

    mysql_format(gDatabase, query, sizeof (query), "%8s|%-8s|%.3s|%6.2s|%2s", word, word, word, word, word);
    ASSERT_SAME(query, "abcde   |   abcde|abc|ab    |abcde");
    mysql_format(gDatabase, query, sizeof (query), "%.3e|%.2q|%.9s", "it's", word, word);
    ASSERT_SAME(query, "it\\'|'ab'|abcde");
}

test RefusesBadQueries() {
    ASSERT_FALSE(mysql_send(MySQL:99, "SELECT 1"));
    ASSERT_FALSE(mysql_tquery(MySQL:99, "SELECT 1"));
    ASSERT_FALSE(mysql_send(gDatabase, "SELECT %z", 1));
    ASSERT_FALSE(mysql_send(gDatabase, "SELECT %i, %i", 1));
    ASSERT_EQ(mysql_query_format(gDatabase, "SELECT * FROM %s", true, "no_such_table"), MYSQL_INVALID_CACHE);
    ASSERT_EQ(mysql_errno(gDatabase), 1146);
}

test KeepsQueriesWithoutValues() {
    new
        query[16],
        text[16]
    ;

    ASSERT(mysql_query_format(gDatabase, "SELECT '100%' AS word", true));
    ASSERT(cache_get_value_name(0, "word", text));
    ASSERT_SAME(text, "100%");
    ASSERT(mysql_send(gDatabase, "SELECT '%i'"));
    mysql_format(gDatabase, query, sizeof (query), "100%%");
    ASSERT_SAME(query, "100%");
}

test SendsWithoutCallback() {
    new
        rows
    ;

    for (new i; i != 20; ++i) {
        ASSERT(mysql_send(gDatabase, "INSERT INTO mysql_queries_test (name, amount) VALUES (%q, %i)", "sent", i));
    }

    ASSERT(mysql_query(gDatabase, "SELECT COUNT(*) AS total, SUM(amount) AS amounts FROM mysql_queries_test WHERE name = 'sent'"));
    ASSERT(cache_get_value_index_int(0, 0, rows));
    ASSERT_EQ(rows, 20);
    ASSERT_EQ(CellInt(0, "amounts"), 190);
}

test ChangesCharset() {
    new
        charset[32]
    ;

    ASSERT(mysql_get_charset(charset, sizeof (charset), gDatabase));
    ASSERT_SAME(charset, "latin1");
    ASSERT(mysql_set_charset("utf8mb4", gDatabase));
    ASSERT(mysql_query(gDatabase, "SELECT @@character_set_client AS client"));
    cache_get_value_name(0, "client", charset);
    ASSERT_SAME(charset, "utf8mb4");
    ASSERT_FALSE(mysql_set_charset("sjis", gDatabase));
    ASSERT(mysql_set_charset("latin1", gDatabase));
    ASSERT(mysql_query(gDatabase, "SELECT @@character_set_client AS client"));
    cache_get_value_name(0, "client", charset);
    ASSERT_SAME(charset, "latin1");
}

test ReadsStatus() {
    new
        status[256]
    ;

    ASSERT(mysql_stat(status, sizeof (status), gDatabase));
    ASSERT_EQ(strfind(status, "Uptime"), 0);
    ASSERT_FALSE(mysql_stat(status, sizeof (status), MySQL:99));
}

test ReadsFieldTypes() {
    ASSERT(mysql_query(gDatabase, "SELECT id, name, amount FROM mysql_queries_test LIMIT 1"));
    ASSERT_EQ(cache_get_field_type(0), MYSQL_TYPE_LONG);
    ASSERT_EQ(cache_get_field_type(1), MYSQL_TYPE_VAR_STRING);
    ASSERT_EQ(cache_get_field_type(3), MYSQL_TYPE_INVALID);
}

test TimesQueries() {
    new
        query[64]
    ;

    ASSERT(mysql_query(gDatabase, "SELECT SLEEP(0.05) AS slept"));
    ASSERT_GE(cache_get_query_exec_time(MILLISECONDS), 40);
    ASSERT_GE(cache_get_query_exec_time(), 40000);
    ASSERT(cache_get_query_string(query));
    ASSERT_SAME(query, "SELECT SLEEP(0.05) AS slept");
}

test RunsFiles() {
    new
        File:file = fopen("mysql_test.sql", io_write)
    ;

    fwrite(file, "-- a comment; with a semicolon\nINSERT INTO mysql_queries_test (name, amount) VALUES ('file; one', 1);\n# another\nINSERT INTO mysql_queries_test (name, amount)\n    VALUES ('file \\' two', 2);\n/* block; */ SELECT COUNT(*) AS total FROM mysql_queries_test WHERE name LIKE 'file%%'\n");
    fclose(file);

    new const
        Cache:ran = mysql_query_file(gDatabase, "mysql_test.sql", true)
    ;

    ASSERT_NE(ran, MYSQL_INVALID_CACHE);
    ASSERT_EQ(cache_num_results(), 3);
    ASSERT(cache_set_result(2));
    ASSERT_EQ(CellInt(0, "total"), 2);
    cache_delete(ran);
    ASSERT_EQ(mysql_query_file(gDatabase, "no_such_file.sql", true), MYSQL_INVALID_CACHE);
    ASSERT_EQ(mysql_query_file(gDatabase, "../server.cfg", true), MYSQL_INVALID_CACHE);
}

test RunsFilesLater() {
    Test_Async(3000);
    ASSERT(mysql_tquery_file(gDatabase, "mysql_test.sql", "OnFileRan", "i", 3));
}

public OnFileRan(context) {
    ASSERT_EQ(context, 3);
    ASSERT_EQ(cache_num_results(), 3);
    cache_set_result(2);
    ASSERT_EQ(CellInt(0, "total"), 4);
    fremove("mysql_test.sql");
    Test_Done();

    return 1;
}

test RunsFilesOfOtherTools() {
    new const
        text[] = "\xEF;\xBB;\xBF;-- the mark of UTF-8 comes first\nDROP PROCEDURE IF EXISTS mysql_files_test;\nDELIMITER $$\nCREATE PROCEDURE mysql_files_test()\nBEGIN\n    SELECT 1;\n    SELECT 2;\nEND$$\ndelimiter ;\n/*!40101 SELECT 3 AS three */;\nDROP PROCEDURE mysql_files_test;\n/* the end */\n",
        File:file = fopen("mysql_test.sql", io_write)
    ;

    for (new i; text[i] != EOS; ++i) {
        fputchar(file, text[i], false);
    }

    fclose(file);

    new const
        Cache:ran = mysql_query_file(gDatabase, "mysql_test.sql", true)
    ;

    ASSERT_NE(ran, MYSQL_INVALID_CACHE);
    ASSERT_EQ(cache_num_results(), 4);
    ASSERT(cache_set_result(2));
    ASSERT_EQ(CellInt(0, "three"), 3);
    cache_delete(ran);
    fremove("mysql_test.sql");
}

test CloseRunsWhatWaits() {
    new const
        MySQL:other = Test_Connect()
    ;

    ASSERT(mysql_is_connected(other));

    for (new i; i != 50; ++i) {
        mysql_send(other, "INSERT INTO mysql_queries_test (name, amount) VALUES ('closing', %i)", i);
    }

    ASSERT(mysql_close(other));
    ASSERT_FALSE(mysql_close(other));
    ASSERT(mysql_query(gDatabase, "SELECT COUNT(*) AS total FROM mysql_queries_test WHERE name = 'closing'"));
    ASSERT_EQ(CellInt(0, "total"), 50);
}

test CountsQueries() {
    new
        sent,
        failed,
        Float:average,
        Float:longest
    ;

    ASSERT(mysql_stats(sent, failed, average, longest, gDatabase));
    ASSERT_GT(sent, 20);
    ASSERT_GE(failed, 2);
    ASSERT(longest > 0.0);
    ASSERT_EQ(mysql_unprocessed_queries(gDatabase), 0);
    ASSERT_EQ(mysql_unprocessed_queries(MySQL:99), -1);
}

public OnTestsFinished(tests, checks, fails) {
    mysql_query(gDatabase, "DROP TABLE IF EXISTS mysql_queries_test", false);
    mysql_close(gDatabase);
    mysql_close(gCaller);

    return 0;
}

main() {}
