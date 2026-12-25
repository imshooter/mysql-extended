#include <open.mp>
#include <mysql>
#include "test.inc"

/**
 * The filterscript of shared.pwn: it connects with the same settings and closes the handle when it
 * is unloaded.
 */

static
    MySQL:gDatabase = MYSQL_INVALID_HANDLE
;

public OnFilterScriptInit() {
    gDatabase = Test_Connect();
    SetSVarInt("shared-side", _:gDatabase);

    return 1;
}

public OnFilterScriptExit() {
    mysql_close(gDatabase);

    return 1;
}
