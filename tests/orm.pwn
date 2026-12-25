#include <open.mp>
#include <mysql>
#include "test.inc"

static const gTests[][MAX_TEST_NAME] = {
    "InsertsNewRows",
    "UpdatesSavedRows",
    "SelectsByKey",
    "FollowsTheNames",
    "FindsNoData",
    "AppliesTheCache",
    "DeletesRows",
    "ClearsVariables",
    "RefusesIncompleteORMs",
    "ForgetsVariables"
};

/**
 * The ORM: variables of the script mapped to a row. The tests make the table mysql_orm_test
 * and drop it when they end.
 */

static
    MySQL:gDatabase = MYSQL_INVALID_HANDLE,
    ORM:gOrm = MYSQL_INVALID_ORM,
    gId,
    gName[24],
    gScore,
    Float:gHealth
;

forward OnInserted(step);
forward OnUpdated(step);
forward OnSelected(step);
forward OnSelectedInPart(step);
forward OnNothing(step);
forward OnDeleted(step);

public OnGameModeInit() {
    gDatabase = Test_Connect();
    mysql_query(gDatabase, "DROP TABLE IF EXISTS mysql_orm_test", false);
    mysql_query(gDatabase, "CREATE TABLE mysql_orm_test (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(24) NOT NULL, score INT NOT NULL, health FLOAT NOT NULL)", false);
    gOrm = orm_create("mysql_orm_test", gDatabase);
    orm_addvar_int(gOrm, gId, "id");
    orm_addvar_string(gOrm, gName, sizeof (gName), "name");
    orm_addvar_int(gOrm, gScore, "score");
    orm_addvar_float(gOrm, gHealth, "health");
    orm_setkey(gOrm, "id");
    Test_Run(gTests);

    return 1;
}

test InsertsNewRows() {
    ASSERT_NE(gOrm, MYSQL_INVALID_ORM);
    gId = 0;
    gName = "O'Neil";
    gScore = 10;
    gHealth = 75.5;
    Test_Async(3000);
    ASSERT(orm_save(gOrm, "OnInserted", "i", 1));
}

public OnInserted(step) {
    ASSERT_EQ(step, 1);
    ASSERT_GT(gId, 0);
    ASSERT_EQ(orm_errno(gOrm), ERROR_OK);
    ASSERT_EQ(cache_insert_id(), gId);
    Test_Done();

    return 1;
}

test UpdatesSavedRows() {
    gScore = 25;
    Test_Async(3000);
    ASSERT(orm_save(gOrm, "OnUpdated", "i", 2));
}

public OnUpdated(step) {
    new
        name[24]
    ;

    ASSERT_EQ(step, 2);
    ASSERT_EQ(cache_affected_rows(), 1);
    ASSERT(mysql_query_format(gDatabase, "SELECT name, score FROM mysql_orm_test WHERE id = %i", true, gId));
    ASSERT_EQ(CellInt(0, "score"), 25);
    cache_get_value_name(0, "name", name);
    ASSERT_SAME(name, "O'Neil");
    Test_Done();

    return 1;
}

test SelectsByKey() {
    gName[0] = EOS;
    gScore = 0;
    gHealth = 0.0;
    Test_Async(3000);
    ASSERT(orm_load(gOrm, "OnSelected", "i", 3));
}

public OnSelected(step) {
    ASSERT_EQ(step, 3);
    ASSERT_EQ(orm_errno(gOrm), ERROR_OK);
    ASSERT_SAME(gName, "O'Neil");
    ASSERT_EQ(gScore, 25);
    ASSERT_NEAR(gHealth, 75.5, 0.001);
    Test_Done();

    return 1;
}

test FollowsTheNames() {
    gScore = 0;
    gHealth = 0.0;
    strcopy(gName, "kept");
    Test_Async(3000);
    ASSERT(orm_load(gOrm, "OnSelectedInPart", "i", 3));
    ASSERT(orm_delvar(gOrm, "name"));
}

public OnSelectedInPart(step) {
    ASSERT_SAME(gName, "kept");
    ASSERT_EQ(gScore, 25);
    ASSERT_NEAR(gHealth, 75.5, 0.001);
    orm_addvar_string(gOrm, gName, sizeof (gName), "name");
    Test_Done();

    return 1;
}

test FindsNoData() {
    new const
        id = gId
    ;

    gId = 999999;
    Test_Async(3000);
    ASSERT(orm_select(gOrm, "OnNothing", "i", id));
}

public OnNothing(step) {
    ASSERT_EQ(orm_errno(gOrm), ERROR_NO_DATA);
    ASSERT_EQ(gScore, 25);
    gId = step;
    Test_Done();

    return 1;
}

test AppliesTheCache() {
    new const
        id = gId
    ;

    ASSERT(mysql_query_format(gDatabase, "SELECT 'Applied' AS name, %i AS id, 7 AS score, 1.5 AS health", true, id));
    gId = 0;
    ASSERT(orm_apply_cache(gOrm, 0));
    ASSERT_EQ(gId, id);
    ASSERT_SAME(gName, "Applied");
    ASSERT_EQ(gScore, 7);
    ASSERT_NEAR(gHealth, 1.5, 0.001);
    ASSERT_FALSE(orm_apply_cache(gOrm, 1));
    ASSERT_FALSE(orm_apply_cache(gOrm, 0, 1));
}

test DeletesRows() {
    Test_Async(3000);
    ASSERT(orm_delete(gOrm, "OnDeleted", "i", 4));
}

public OnDeleted(step) {
    ASSERT_EQ(step, 4);
    ASSERT_EQ(cache_affected_rows(), 1);
    ASSERT(mysql_query(gDatabase, "SELECT COUNT(*) AS total FROM mysql_orm_test"));
    ASSERT_EQ(CellInt(0, "total"), 0);
    Test_Done();

    return 1;
}

test ClearsVariables() {
    gId = 5;
    gScore = 6;
    gHealth = 7.0;
    gName = "full";
    ASSERT(orm_clear_vars(gOrm));
    ASSERT_EQ(gId, 0);
    ASSERT_EQ(gScore, 0);
    ASSERT_NEAR(gHealth, 0.0, 0.0001);
    ASSERT_SAME(gName, "");
}

test RefusesIncompleteORMs() {
    new const
        ORM:empty = orm_create("mysql_orm_test", gDatabase)
    ;

    new
        id
    ;

    ASSERT_FALSE(orm_select(empty));
    ASSERT_FALSE(orm_delete(empty));
    orm_addvar_int(empty, id, "id");
    ASSERT_FALSE(orm_addvar_int(empty, id, "id"));
    ASSERT_FALSE(orm_setkey(empty, "missing"));
    ASSERT(orm_setkey(empty, "id"));
    ASSERT_FALSE(orm_update(empty));
    ASSERT_FALSE(orm_select(empty, "NoSuchPublic"));
    ASSERT_EQ(orm_create("", gDatabase), MYSQL_INVALID_ORM);
    ASSERT_EQ(orm_create("mysql_orm_test", MySQL:99), MYSQL_INVALID_ORM);
    ASSERT(orm_destroy(empty));
    ASSERT_FALSE(orm_destroy(empty));
    ASSERT_EQ(orm_errno(empty), ERROR_INVALID);
}

test ForgetsVariables() {
    ASSERT(orm_delvar(gOrm, "health"));
    ASSERT_FALSE(orm_delvar(gOrm, "health"));
    ASSERT(orm_delvar(gOrm, "id"));
    ASSERT_FALSE(orm_select(gOrm));
}

public OnTestsFinished(tests, checks, fails) {
    orm_destroy(gOrm);
    mysql_query(gDatabase, "DROP TABLE IF EXISTS mysql_orm_test", false);
    mysql_close(gDatabase);

    return 1;
}

main() {}
