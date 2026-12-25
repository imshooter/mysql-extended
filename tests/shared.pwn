#include <open.mp>
#include <mysql>
#include "test.inc"

static const gTests[][MAX_TEST_NAME] = {
    "GivesScriptsOneHandle",
    "KeepsWhatAnotherScriptUses",
    "ClosesWithTheLastScript"
};

/**
 * One connection of two scripts, this one and the filterscript shared-side.pwn, that may be loaded
 * before it.
 */

static
    MySQL:gDatabase = MYSQL_INVALID_HANDLE
;

public OnGameModeInit() {
    Test_Run(gTests);

    return 1;
}

test GivesScriptsOneHandle() {
    SendRconCommand("loadfs shared-side");
    gDatabase = Test_Connect();
    ASSERT_NE(gDatabase, MYSQL_INVALID_HANDLE);
    ASSERT_EQ(gDatabase, GetSVarInt("shared-side"));
}

test KeepsWhatAnotherScriptUses() {
    SendRconCommand("unloadfs shared-side");
    ASSERT(mysql_is_connected(gDatabase));
    ASSERT(mysql_query(gDatabase, "SELECT 1"));
    SetSVarInt("shared-side", 0);
    SendRconCommand("loadfs shared-side");
    ASSERT_EQ(gDatabase, GetSVarInt("shared-side"));
    SendRconCommand("unloadfs shared-side");
    ASSERT(mysql_is_connected(gDatabase));
}

test ClosesWithTheLastScript() {
    SendRconCommand("loadfs shared-side");
    ASSERT(mysql_close(gDatabase));
    ASSERT(mysql_is_connected(gDatabase));
    SendRconCommand("unloadfs shared-side");
    ASSERT_FALSE(mysql_is_connected(gDatabase));
}

main() {}
