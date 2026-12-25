#if defined _INC_MYSQL
    #endinput
#endif
#define _INC_MYSQL

/**
 * mysql, a MySQL and MariaDB plugin for open.mp and SA-MP.
 *
 * The natives keep the names scripts of SA-MP have long used for MySQL, as `mysql_tquery` and
 * `cache_get_value_name_int`, and each comes again with an open.mp name, as `MySQL_ThreadedQuery` and
 * `Cache_GetValueNameInt`. Both names call the same native. The same binary loads as an open.mp
 * component or as a legacy plugin.
 *
 * A handle holds one connection that runs `mysql_tquery` in the order the queries were sent, and a
 * pool of connections for `mysql_pquery`. Every connection lives on a thread of its own, connects when
 * it first has work and again when it is lost. A finished query calls its public on the next server
 * tick with the values of its format, and its result is the active cache while the public runs. A
 * failed query calls `OnQueryError` instead, unless the handle has `ERROR_CALLBACK`.
 *
 * Callback formats take `d` and `i` for integers, `f` and `b` for floats and bools, `s` for strings,
 * `a` for an array followed by `d` or `i` with its size, and `r` for a reference.
 *
 * Queries are formatted by the plugin, with no length limit in the natives that send them, and sent
 * as they are when no value follows them. `%d`, `%i`, `%u`, `%o`, `%x` and `%X` write integers,
 * with flags, width and precision as in `printf`. `%b` writes one in binary. `%f` writes a float
 * with as many digits as it needs, or `%.4f` with four decimals, and `%F`, `%g`, `%G`, `%a` and
 * `%A` as in `printf`. `%s` writes a string as it is, `%e` escapes it for a string literal and `%q`
 * escapes it and puts it between quotes, and `%.24e` takes only its first 24 characters. `%j` writes
 * a string as a JSON string, and escapes it too inside a string literal of the query. `%Q` writes the
 * text of a query being built. `%%` writes a percent sign.
 *
 * The plugin also offers queries built a piece at a time, prepared statements, batches of rows sent
 * in one command, transactions, an ORM, JSON cells, and passwords hashed with Argon2id or bcrypt on
 * threads of the plugin.
 */

/**
 * # Header
 */

#define ER_DBACCESS_DENIED_ERROR        (1044)
#define ER_ACCESS_DENIED_ERROR          (1045)
#define ER_UNKNOWN_TABLE                (1109)
#define ER_SYNTAX_ERROR                 (1149)
#define CR_SERVER_GONE_ERROR            (2006)
#define CR_SERVER_LOST                  (2013)
#define CR_COMMAND_OUT_OF_SYNC          (2014)
#define CR_SERVER_LOST_EXTENDED         (2055)

#define MYSQL_DEFAULT_HANDLE            (MySQL:1)
#define MYSQL_INVALID_HANDLE            (MySQL:0)
#define MYSQL_INVALID_CACHE             (Cache:0)
#define MYSQL_INVALID_ORM               (ORM:0)
#define MYSQL_INVALID_OPTIONS           (MySQLOpt:0)
#define MYSQL_INVALID_BUILDER           (Builder:0)
#define MYSQL_INVALID_STATEMENT         (Statement:0)
#define MYSQL_INVALID_BATCH             (Batch:0)
#define MYSQL_INVALID_TRANSACTION       (Transaction:0)

#if defined CUSTOM_TAG_TYPES
    #define MYSQL_TAGS                  {Float, Builder, CUSTOM_TAG_TYPES, _}
#else
    #define MYSQL_TAGS                  {Float, Builder, _}
#endif

#define MYSQL_ARGON2_MEMORY             (19456)
#define MYSQL_ARGON2_ITERATIONS         (2)
#define MYSQL_ARGON2_PARALLELISM        (1)
#define MYSQL_BCRYPT_COST               (12)
#define MYSQL_HASH_LENGTH               (128)

enum E_LOGLEVEL {
    NONE = 0,
    DEBUG = 1,
    INFO = 2,
    WARNING = 4,
    ERROR = 8,

    ALL = ERROR | WARNING | INFO | DEBUG
};

enum E_ORM_ERROR {
    ERROR_INVALID,
    ERROR_OK,
    ERROR_NO_DATA
};

enum E_MYSQL_GLOBAL_OPTION {
    DUPLICATE_CONNECTIONS,
    DUPLICATE_CONNECTION_WARNING
};

enum E_MYSQL_OPTION {
    AUTO_RECONNECT,
    MULTI_STATEMENTS,
    POOL_SIZE,
    SERVER_PORT,
    SSL_ENABLE,
    SSL_KEY_FILE,
    SSL_CERT_FILE,
    SSL_CA_FILE,
    SSL_CA_PATH,
    SSL_CIPHER,
    SSL_VERIFY,
    SSL_CRL_FILE,
    SSL_CRL_PATH,
    TLS_VERSION,
    SSL_FINGERPRINT,
    CHARSET,
    CONNECT_TIMEOUT,
    READ_TIMEOUT,
    WRITE_TIMEOUT,
    SLOW_QUERY,
    MAX_QUERY_LENGTH,
    MAX_PENDING,
    MAX_QUERIES_PER_SECOND,
    ERROR_CALLBACK
};

enum E_MYSQL_FIELD_TYPE {
    MYSQL_TYPE_INVALID = -1,
    MYSQL_TYPE_DECIMAL = 0,
    MYSQL_TYPE_TINY,
    MYSQL_TYPE_SHORT,
    MYSQL_TYPE_LONG,
    MYSQL_TYPE_FLOAT,
    MYSQL_TYPE_DOUBLE,
    MYSQL_TYPE_NULL,
    MYSQL_TYPE_TIMESTAMP,
    MYSQL_TYPE_LONGLONG,
    MYSQL_TYPE_INT24,
    MYSQL_TYPE_DATE,
    MYSQL_TYPE_TIME,
    MYSQL_TYPE_DATETIME,
    MYSQL_TYPE_YEAR,
    MYSQL_TYPE_NEWDATE,
    MYSQL_TYPE_VARCHAR,
    MYSQL_TYPE_BIT,
    MYSQL_TYPE_TIMESTAMP2,
    MYSQL_TYPE_DATETIME2,
    MYSQL_TYPE_TIME2,
    MYSQL_TYPE_JSON = 245,
    MYSQL_TYPE_NEWDECIMAL = 246,
    MYSQL_TYPE_ENUM = 247,
    MYSQL_TYPE_SET = 248,
    MYSQL_TYPE_TINY_BLOB = 249,
    MYSQL_TYPE_MEDIUM_BLOB = 250,
    MYSQL_TYPE_LONG_BLOB = 251,
    MYSQL_TYPE_BLOB = 252,
    MYSQL_TYPE_VAR_STRING = 253,
    MYSQL_TYPE_STRING = 254,
    MYSQL_TYPE_GEOMETRY = 255
};

enum E_MYSQL_EXECTIME_UNIT {
    MILLISECONDS,
    MICROSECONDS
};

enum E_MYSQL_JSON_TYPE {
    MYSQL_JSON_NONE,
    MYSQL_JSON_NULL,
    MYSQL_JSON_BOOL,
    MYSQL_JSON_INT,
    MYSQL_JSON_FLOAT,
    MYSQL_JSON_STRING,
    MYSQL_JSON_ARRAY,
    MYSQL_JSON_OBJECT
};

/**
 * # Functions
 */

/**
 * @brief      Connect to a database.
 *
 * The connection is made before the native returns. When it fails, the handle is still given,
 * `mysql_errno` tells why, and every query tries to connect again, half a second after the first
 * failure and twice as long after each next one, up to five seconds. Unless
 * `DUPLICATE_CONNECTIONS` is set, the same server, account and database give the handle opened
 * already.
 *
 * @param      host       Name or address of the server.
 * @param      user       Account to log in with.
 * @param      password   Password of the account.
 * @param      database   Database the queries use.
 * @param      option_id  Options from `mysql_init_options`, or none.
 *
 * @return     - the handle
 *             - `MYSQL_INVALID_HANDLE` the options do not exist
 */
native MySQL:mysql_connect(const host[], const user[], const password[], const database[], MySQLOpt:option_id = MYSQL_INVALID_OPTIONS);

/**
 * @brief      Connect to a database with the settings of a file.
 *
 * The file has a `key = value` setting on each line: `hostname`,
 * `username`, `password`, `database`, `server_port`, `auto_reconnect`, `multi_statements`,
 * `pool_size`, `ssl_enable`, `ssl_key_file`, `ssl_cert_file`, `ssl_ca_file`, `ssl_ca_path` and
 * `ssl_cipher`, and the lower case names of the other `E_MYSQL_OPTION` values. A value takes
 * `${NAME}` from the environment of the server, as `password = ${MYSQL_PASSWORD}`.
 *
 * @param      file_name  Path of the file. A relative path is looked for in `scriptfiles` first,
 *                        then from the folder of the server.
 *
 * @return     - the handle
 *             - `MYSQL_INVALID_HANDLE` the file cannot be read or has a setting that is not valid
 */
native MySQL:mysql_connect_file(const file_name[] = "mysql.ini");

/**
 * @brief      Close a handle after the queries it is running.
 *
 * It stays open while another script that connected with the same settings has it.
 *
 * @param      handle  The handle.
 *
 * @return     - `true` it was closed, or left to the other scripts
 *             - `false` it does not exist
 */
native bool:mysql_close(MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      The queries of a handle that are waiting or running.
 *
 * @param      handle  The handle.
 *
 * @return     - the number of queries
 *             - `-1` the handle does not exist
 */
native mysql_unprocessed_queries(MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      Set an option of the plugin.
 *
 * @param      type   `DUPLICATE_CONNECTIONS` lets `mysql_connect` open a second handle with the same
 *                    settings, and `DUPLICATE_CONNECTION_WARNING` logs when it gives one again.
 * @param      value  `true` or `false`.
 *
 * @return     - `true` it was set
 *             - `false` the option does not exist
 */
native bool:mysql_global_options(E_MYSQL_GLOBAL_OPTION:type, value);

/**
 * @brief      Create a set of options for `mysql_connect`.
 *
 * @return     The options, with every setting at its default.
 */
native MySQLOpt:mysql_init_options();

/**
 * @brief      Set an option of a set.
 *
 * `AUTO_RECONNECT` is always on. `POOL_SIZE` is the connections of `mysql_pquery`, `4` by default,
 * from `0` to `32`. `CHARSET` is the character set, `latin1` by default, the code page of the game.
 * `SSL_ENABLE` requires TLS, and `SSL_VERIFY` also verifies the certificate of the server against
 * `SSL_CA_FILE` or `SSL_CA_PATH`. `SSL_FINGERPRINT` requires the certificate of the server to have
 * that SHA1 to SHA512 fingerprint. `TLS_VERSION` holds the versions allowed, as `TLSv1.2,TLSv1.3`,
 * and `SSL_CIPHER` the ciphers of TLS 1.2 by their OpenSSL names. On Windows only one of the two can
 * be set. `CONNECT_TIMEOUT`, `READ_TIMEOUT` and `WRITE_TIMEOUT` are seconds, and `SLOW_QUERY` the
 * milliseconds from which a query is logged. `MAX_QUERY_LENGTH`, `MAX_PENDING` and
 * `MAX_QUERIES_PER_SECOND` refuse queries past them, and `0` sets no limit. `ERROR_CALLBACK` calls
 * the public of a failed query too, after `OnQueryError`.
 *
 * @param      option_id  The options.
 * @param      type       The option.
 * @param      ...        Its value, an integer, a bool or a string.
 *
 * @return     - `true` it was set
 *             - `false` the options or the option do not exist, or the value is not valid
 */
native bool:mysql_set_option(MySQLOpt:option_id, E_MYSQL_OPTION:type, ...);

/**
 * @brief      Choose what the plugin logs.
 *
 * `ERROR` logs failed queries, `WARNING` refused queries, slow queries, missing fields and natives
 * given values that are not valid, `INFO` connections, and `DEBUG` every query with its time.
 *
 * @param      loglevel  The levels, joined with `|`.
 *
 * @return     `true`
 */
native bool:mysql_log(E_LOGLEVEL:loglevel = ERROR | WARNING);

/**
 * @brief      The error of the last query of a handle given to the script, or of its connection.
 *
 * Inside the public of a query with `ERROR_CALLBACK`, it is the error of that query.
 *
 * @param      handle  The handle.
 *
 * @return     - the error number of MySQL
 *             - `0` there was no error
 *             - `-1` the handle does not exist
 */
native mysql_errno(MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      The message of the error `mysql_errno` gives.
 *
 * @param      destination  Array for the message.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` it was written
 *             - `false` the handle does not exist
 */
native bool:mysql_error(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      Escape a string for a string literal.
 *
 * @param      source       The string.
 * @param      destination  Array for the escaped string.
 * @param      max_len      Size of the array.
 * @param      handle       Handle whose escaping is used.
 *
 * @return     - the length of the escaped string
 *             - `-1` it does not fit, and the array is left as it was, or the handle is not connected
 */
native mysql_escape_string(const source[], destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      Format a query into an array.
 *
 * @param      handle   Handle whose escaping is used.
 * @param      output   Array for the query.
 * @param      max_len  Size of the array.
 * @param      format   The query, formatted with the values after it.
 * @param      ...      The values of the query, formatted into it.
 *
 * @return     - the length of the query
 *             - `0` it does not fit, and the array is left empty, or the format is not valid
 */
native mysql_format(MySQL:handle, output[], max_len, const format[], MYSQL_TAGS:...);

/**
 * @brief      Change the character set of a handle, for the queries sent after it.
 *
 * @param      charset  The character set, as `utf8mb4`.
 * @param      handle   The handle.
 *
 * @return     - `true` it was changed
 *             - `false` the handle does not exist, or the character set cannot be escaped safely
 */
native bool:mysql_set_charset(const charset[], MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      The character set of a handle.
 *
 * @param      destination  Array for the name.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` it was written
 *             - `false` the handle does not exist
 */
native bool:mysql_get_charset(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      The status line of the server, waiting for the queries sent before it.
 *
 * @param      destination  Array for the status.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` it was written
 *             - `false` the handle does not exist, or the server did not answer
 */
native bool:mysql_stat(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      Whether the connection of a handle that runs ordered queries is open.
 *
 * @param      handle  The handle.
 *
 * @return     - `true` it is open
 *             - `false` it is not, or the handle does not exist
 */
native bool:mysql_is_connected(MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      The TLS version and cipher of the connection of a handle that runs ordered queries.
 *
 * @param      destination  Array for them, as `TLSv1.3 TLS_AES_256_GCM_SHA384`.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` the connection uses TLS
 *             - `false` it does not, it is not open, or the handle does not exist
 */
native bool:mysql_get_tls(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      What a handle ran since it was opened.
 *
 * @param      sent     Variable for the queries sent.
 * @param      failed   Variable for the queries that failed.
 * @param      average  Variable for the milliseconds a query took on average.
 * @param      longest  Variable for the milliseconds of the longest query.
 * @param      handle   The handle.
 *
 * @return     - `true` they were written
 *             - `false` the handle does not exist
 */
native bool:mysql_stats(&sent, &failed, &Float:average, &Float:longest, MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      Send a query that runs after the queries sent before it, and call a public when it is
 *             done.
 *
 * @param      handle    Handle to send it through.
 * @param      query     The query.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:mysql_tquery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Send a query that any connection of the pool runs, out of order with the rest, and call a
 *             public when it is done.
 *
 * Without a pool it runs in order, as `mysql_tquery` does.
 *
 * @param      handle    Handle to send it through.
 * @param      query     The query.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:mysql_pquery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Run a query and wait for it, after the queries sent before it.
 *
 * The server stops while it waits, so it suits the tables made at start up. A saved result is the
 * active cache until another one is chosen, and stays until `cache_delete`.
 *
 * @param      handle     Handle to run it through.
 * @param      query      The query.
 * @param      use_cache  Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:mysql_query(MySQL:handle, const query[], bool:use_cache = true);

/**
 * @brief      Format and send a query that runs after the queries sent before it, and call a public
 *             when it is done.
 *
 * The values of the public come first, as many as `format` has letters, then the values of the
 * query.
 *
 *     mysql_tquery_format(handle, "SELECT * FROM players WHERE id = %i", "OnPlayerLoad", "i", playerid, id);
 *
 * @param      handle    Handle to send it through.
 * @param      query     The query, formatted with the values after those of the public, or sent as
 *                       it is without any.
 * @param      callback  Public to call, or `""`.
 * @param      format    Letters of the values the public receives, or `""`.
 * @param      ...       The values of the public, then those of the query.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the callback is not a public of the script, the
 *               values do not match the formats, or a limit of the handle refused it
 */
native bool:mysql_tquery_format(MySQL:handle, const query[], const callback[], const format[], MYSQL_TAGS:...);

/**
 * @brief      Format and send a query that any connection of the pool runs, and call a public when it is
 *             done.
 *
 * The values of the public come first, as many as `format` has letters, then the values of the
 * query.
 *
 * @param      handle    Handle to send it through.
 * @param      query     The query, formatted with the values after those of the public, or sent as
 *                       it is without any.
 * @param      callback  Public to call, or `""`.
 * @param      format    Letters of the values the public receives, or `""`.
 * @param      ...       The values of the public, then those of the query.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the callback is not a public of the script, the
 *               values do not match the formats, or a limit of the handle refused it
 */
native bool:mysql_pquery_format(MySQL:handle, const query[], const callback[], const format[], MYSQL_TAGS:...);

/**
 * @brief      Format a query, run it and wait for it, after the queries sent before it.
 *
 * @param      handle     Handle to run it through.
 * @param      query      The query, formatted with the values after it, or taken as it is without
 *                        any.
 * @param      use_cache  Whether to keep its result.
 * @param      ...        The values of the query.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:mysql_query_format(MySQL:handle, const query[], bool:use_cache, MYSQL_TAGS:...);

/**
 * @brief      Format and send a query that needs no answer, after the queries sent before it.
 *
 * @param      handle  Handle to send it through.
 * @param      query   The query, formatted with the values after it, or taken as it is without any.
 * @param      ...     The values of the query.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the format is not valid, or a limit of the handle
 *               refused it
 */
native bool:mysql_send(MySQL:handle, const query[], MYSQL_TAGS:...);

/**
 * @brief      Send the queries of a file in `scriptfiles`, one after another, and call a public when
 *             they are done.
 *
 * The queries are split at semicolons outside quotes and comments, or at what a `DELIMITER` line
 * sets. They stop at the first that fails. Each query gives a result of the cache, which
 * `cache_set_result` chooses.
 *
 * @param      handle     Handle to send them through.
 * @param      file_path  Path of the file inside `scriptfiles`.
 * @param      callback   Public to call, or none.
 * @param      format     Letters of the values the public receives.
 * @param      ...        The values.
 *
 * @return     - `true` they were sent
 *             - `false` the handle does not exist, the file cannot be read or has no query, the
 *               callback is not a public of the script, or the format does not match the values
 */
native bool:mysql_tquery_file(MySQL:handle, const file_path[], const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Run the queries of a file in `scriptfiles` and wait for them.
 *
 * @param      handle     Handle to run them through.
 * @param      file_path  Path of the file inside `scriptfiles`.
 * @param      use_cache  Whether to keep their results.
 *
 * @return     - the results
 *             - `MYSQL_INVALID_CACHE` one failed, or `use_cache` is `false`
 */
native Cache:mysql_query_file(MySQL:handle, const file_path[], bool:use_cache = false);

/**
 * @brief      The rows of the active cache.
 *
 * @param      destination  Variable for the number of rows.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:cache_get_row_count(&destination);

/**
 * @brief      The fields of the active cache.
 *
 * @param      destination  Variable for the number of fields.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:cache_get_field_count(&destination);

/**
 * @brief      The results of the active cache, one for each statement that ran.
 *
 * @param      destination  Variable for the number of results.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:cache_get_result_count(&destination);

/**
 * @brief      The name of a field of the active cache.
 *
 * @param      field_index  The field, from `0`.
 * @param      destination  Array for the name.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the field does not exist
 */
native bool:cache_get_field_name(field_index, destination[], max_len = sizeof (destination));

/**
 * @brief      The type of a field of the active cache.
 *
 * @param      field_index  The field, from `0`.
 *
 * @return     - the type
 *             - `MYSQL_TYPE_INVALID` no cache is active, or the field does not exist
 */
native E_MYSQL_FIELD_TYPE:cache_get_field_type(field_index);

/**
 * @brief      The index of a field of the active cache.
 *
 * @param      column_name  The name of the field, in any case.
 *
 * @return     - the field, from `0`
 *             - `-1` no cache is active, or the field does not exist
 */
native cache_get_field_index(const column_name[]);

/**
 * @brief      Choose the result of the active cache that is read.
 *
 * @param      result_index  The result, from `0`.
 *
 * @return     - `true` it was chosen
 *             - `false` no cache is active, or the result does not exist
 */
native bool:cache_set_result(result_index);

/**
 * @brief      The rows of the active cache, or `0` when none is active.
 *
 * @return     The number of rows.
 */
stock cache_num_rows() {
    new
        row_count
    ;

    cache_get_row_count(row_count);

    return row_count;
}

/**
 * @brief      The fields of the active cache, or `0` when none is active.
 *
 * @return     The number of fields.
 */
stock cache_num_fields() {
    new
        field_count
    ;

    cache_get_field_count(field_count);

    return field_count;
}

/**
 * @brief      The results of the active cache, or `0` when none is active.
 *
 * @return     The number of results.
 */
stock cache_num_results() {
    new
        result_count
    ;

    cache_get_result_count(result_count);

    return result_count;
}

/**
 * @brief      Read a cell of the active cache as a string, by the index of its field.
 *
 * A NULL cell reads as `NULL`.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Array for the value.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:cache_get_value_index(row_idx, column_idx, destination[], max_len = sizeof (destination));

/**
 * @brief      Read a cell of the active cache as an integer, by the index of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:cache_get_value_index_int(row_idx, column_idx, &destination);

/**
 * @brief      Read a cell of the active cache as a float, by the index of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:cache_get_value_index_float(row_idx, column_idx, &Float:destination);

/**
 * @brief      Read a cell of the active cache as a bool, by the index of its field.
 *
 * `true` and any number but `0` are true.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:cache_get_value_index_bool(row_idx, column_idx, &bool:destination);

/**
 * @brief      Whether a cell of the active cache is NULL, by the index of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the answer.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:cache_is_value_index_null(row_idx, column_idx, &bool:destination);

/**
 * @brief      The length of a cell of the active cache as a string, by the index of its field, for an
 *             array made to its size.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 *
 * @return     - the characters of the string, without its end
 *             - `-1` no cache is active, the row or field does not exist, or the cell is NULL
 */
native cache_get_value_index_length(row_idx, column_idx);

/**
 * @brief      Read a cell of the active cache as a string, by the name of its field.
 *
 * A NULL cell reads as `NULL`.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Array for the value.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:cache_get_value_name(row_idx, const column_name[], destination[], max_len = sizeof (destination));

/**
 * @brief      Read a cell of the active cache as an integer, by the name of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:cache_get_value_name_int(row_idx, const column_name[], &destination);

/**
 * @brief      Read a cell of the active cache as a float, by the name of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:cache_get_value_name_float(row_idx, const column_name[], &Float:destination);

/**
 * @brief      Read a cell of the active cache as a bool, by the name of its field.
 *
 * `true` and any number but `0` are true.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:cache_get_value_name_bool(row_idx, const column_name[], &bool:destination);

/**
 * @brief      Whether a cell of the active cache is NULL, by the name of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the answer.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:cache_is_value_name_null(row_idx, const column_name[], &bool:destination);

/**
 * @brief      The length of a cell of the active cache as a string, by the name of its field, for an
 *             array made to its size.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 *
 * @return     - the characters of the string, without its end
 *             - `-1` no cache is active, the row or field does not exist, or the cell is NULL
 */
native cache_get_value_name_length(row_idx, const column_name[]);

/**
 * `cache_get_value`, `cache_get_value_int`, `cache_get_value_float`, `cache_get_value_bool`,
 * `cache_get_value_length` and `cache_is_value_null` read a cell by the name of its field when it is
 * written between quotes, and by its index otherwise. A name held in an array goes to the `_name`
 * natives.
 */
#define cache_get_value(%0) (_:MYSQL_CACHE_GET_VALUE:cache_get_value_index(%0))
#define MYSQL_CACHE_GET_VALUE:cache_get_value_index(%0,"%1",%2) cache_get_value_name(%0,#%1,%2)
#define cache_get_value_int(%0) (_:MYSQL_CACHE_GET_VALUE_INT:cache_get_value_index_int(%0))
#define MYSQL_CACHE_GET_VALUE_INT:cache_get_value_index_int(%0,"%1",%2) cache_get_value_name_int(%0,#%1,%2)
#define cache_get_value_float(%0) (_:MYSQL_CACHE_GET_VALUE_FLOAT:cache_get_value_index_float(%0))
#define MYSQL_CACHE_GET_VALUE_FLOAT:cache_get_value_index_float(%0,"%1",%2) cache_get_value_name_float(%0,#%1,%2)
#define cache_get_value_bool(%0) (_:MYSQL_CACHE_GET_VALUE_BOOL:cache_get_value_index_bool(%0))
#define MYSQL_CACHE_GET_VALUE_BOOL:cache_get_value_index_bool(%0,"%1",%2) cache_get_value_name_bool(%0,#%1,%2)
#define cache_get_value_length(%0) (_:MYSQL_CACHE_GET_VALUE_LENGTH:cache_get_value_index_length(%0))
#define MYSQL_CACHE_GET_VALUE_LENGTH:cache_get_value_index_length(%0,"%1") cache_get_value_name_length(%0,#%1)
#define cache_is_value_null(%0) (_:MYSQL_CACHE_IS_VALUE_NULL:cache_is_value_index_null(%0))
#define MYSQL_CACHE_IS_VALUE_NULL:cache_is_value_index_null(%0,"%1",%2) cache_is_value_name_null(%0,#%1,%2)

/**
 * @brief      Read the fields of a row of the active cache, in order, into variables.
 *
 * Each letter of `format` reads the next field: `i` or `d` an integer, `f` a float, `b` a bool and
 * `s[32]` a string with the size of its array. `-` skips a field. A NULL cell reads as `0` or as an
 * empty string.
 *
 *     cache_get_row(row, "s[37]is[64]f", uuid, slot, name, price);
 *
 * @param      row_idx  The row, from `0`.
 * @param      format   The fields to read.
 * @param      ...      The variables.
 *
 * @return     How many fields were read.
 */
native cache_get_row(row_idx, const format[], {Float, _}:...);

/**
 * @brief      Keep the active cache after its public returns.
 *
 * @return     - the saved cache, which `cache_set_active` reads again and `cache_delete` frees
 *             - `MYSQL_INVALID_CACHE` no cache is active
 */
native Cache:cache_save();

/**
 * @brief      Free a saved cache. When it is active, the one active before it is active again, as the
 *             answer of the public that runs.
 *
 * @param      cache_id  The cache.
 *
 * @return     - `true` it was freed
 *             - `false` it does not exist
 */
native bool:cache_delete(Cache:cache_id);

/**
 * @brief      Make a saved cache the active one, until the public that runs returns, or until another is
 *             chosen.
 *
 * @param      cache_id  The cache.
 *
 * @return     - `true` it is active
 *             - `false` it does not exist
 */
native bool:cache_set_active(Cache:cache_id);

/**
 * @brief      Leave no cache active.
 *
 * @return     `true`
 */
native bool:cache_unset_active();

/**
 * @brief      Whether a cache is active.
 *
 * @return     - `true` one is active
 *             - `false` none is
 */
native bool:cache_is_any_active();

/**
 * @brief      Whether a saved cache exists.
 *
 * @param      cache_id  The cache.
 *
 * @return     - `true` it exists
 *             - `false` it does not
 */
native bool:cache_is_valid(Cache:cache_id);

/**
 * @brief      The rows the query of the active cache changed.
 *
 * @return     - the number of rows
 *             - `-1` no cache is active
 */
native cache_affected_rows();

/**
 * @brief      The value an `AUTO_INCREMENT` column took in the query of the active cache.
 *
 * @return     - the value
 *             - `0` the query inserted no such value
 *             - `-1` no cache is active
 */
native cache_insert_id();

/**
 * @brief      The warnings the query of the active cache raised.
 *
 * @return     - the number of warnings
 *             - `-1` no cache is active
 */
native cache_warning_count();

/**
 * @brief      The time the query of the active cache took to run.
 *
 * @param      unit  `MILLISECONDS` or `MICROSECONDS`.
 *
 * @return     - the time
 *             - `-1` no cache is active
 */
native cache_get_query_exec_time(E_MYSQL_EXECTIME_UNIT:unit = MICROSECONDS);

/**
 * @brief      The text of the query of the active cache.
 *
 * @param      destination  Array for the query.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:cache_get_query_string(destination[], max_len = sizeof (destination));

/**
 * @brief      The error of the query of the active cache, as inside the public of a failed query on a
 *             handle with `ERROR_CALLBACK`.
 *
 * @return     - the error number of MySQL
 *             - `0` the query ran
 *             - `-1` no cache is active
 */
native cache_get_errno();

/**
 * @brief      The type of a value inside a JSON cell of the active cache.
 *
 * A JSON cell is parsed the first time it is read. A key is a member of the top object, or a JSON
 * Pointer when it starts with a slash, as `/position/0`. With the `latin1` character set, keys and
 * strings are in the code page of the game.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 *
 * @return     - the type
 *             - `MYSQL_JSON_NONE` the cell, the key or the JSON is missing
 */
native E_MYSQL_JSON_TYPE:cache_get_json_type(row_idx, const column_name[], const key[] = "");

/**
 * @brief      The members of an object or the items of an array inside a JSON cell of the active cache.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 *
 * @return     - the number of members or items
 *             - `0` the value is no object nor array, or it is missing
 */
native cache_get_json_count(row_idx, const column_name[], const key[] = "");

/**
 * @brief      The name of a member of an object inside a JSON cell of the active cache, by its position.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      index        The position of the member, from `0`.
 * @param      destination  Array for the name.
 * @param      max_len      Size of the array.
 * @param      path         The key of the object, or `""` for the whole cell.
 *
 * @return     - `true` it was written
 *             - `false` the value is no object, or it has no such member
 */
native bool:cache_get_json_key(row_idx, const column_name[], index, destination[], max_len = sizeof (destination), const path[] = "");

/**
 * @brief      Read a value inside a JSON cell of the active cache as a string. Objects and arrays read
 *             as their JSON.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Array for the value.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing or JSON null, and the array is left as it was
 */
native bool:cache_get_json_value(row_idx, const column_name[], const key[], destination[], max_len = sizeof (destination));

/**
 * @brief      Read a value inside a JSON cell of the active cache as an integer.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Variable for the value, left as it was when it is not read.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing, or is no number, bool nor string
 */
native bool:cache_get_json_int(row_idx, const column_name[], const key[], &destination);

/**
 * @brief      Read a value inside a JSON cell of the active cache as a float.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Variable for the value, left as it was when it is not read.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing, or is no number, bool nor string
 */
native bool:cache_get_json_float(row_idx, const column_name[], const key[], &Float:destination);

/**
 * @brief      Read a value inside a JSON cell of the active cache as a bool.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Variable for the value, left as it was when it is not read.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing, or is no number, bool nor string
 */
native bool:cache_get_json_bool(row_idx, const column_name[], const key[], &bool:destination);

/**
 * @brief      Create an ORM, a row of a table mapped to variables of the script.
 *
 * @param      table   The table.
 * @param      handle  Handle its queries go through.
 *
 * @return     - the ORM
 *             - `MYSQL_INVALID_ORM` the handle does not exist, or the table has no name
 */
native ORM:orm_create(const table[], MySQL:handle = MYSQL_DEFAULT_HANDLE);

/**
 * @brief      Destroy an ORM.
 *
 * @param      id  The ORM.
 *
 * @return     - `true` it was destroyed
 *             - `false` it does not exist
 */
native bool:orm_destroy(ORM:id);

/**
 * @brief      The outcome of the last `orm_select` of an ORM.
 *
 * @param      id  The ORM.
 *
 * @return     - `ERROR_OK` a row was read, or the last query was no select
 *             - `ERROR_NO_DATA` no row has the key
 *             - `ERROR_INVALID` the ORM does not exist
 */
native E_ORM_ERROR:orm_errno(ORM:id);

/**
 * @brief      Write a row of the active cache into the variables of an ORM, the key included, by the
 *             names of their fields.
 *
 * @param      id          The ORM.
 * @param      row_idx     The row, from `0`.
 * @param      result_idx  The result, from `0`.
 *
 * @return     - `true` it was written
 *             - `false` the ORM does not exist, no cache is active, or the row does not exist
 */
native bool:orm_apply_cache(ORM:id, row_idx, result_idx = 0);

/**
 * @brief      Read the row with the key of an ORM into its variables, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:orm_select(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Write the variables of an ORM into the row with its key, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:orm_update(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Insert the variables of an ORM as a new row, set an integer key to the new
 *             `AUTO_INCREMENT` value, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:orm_insert(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Delete the row with the key of an ORM, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key, the callback is not a public of the
 *               script, or the format does not match the values
 */
native bool:orm_delete(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Read the row with the key of an ORM into its variables, as `orm_select` does.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:orm_load(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_select;

/**
 * @brief      Update the row of an ORM when its key is set, or insert one when the key is `0` or empty,
 *             then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:orm_save(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Map an integer variable to a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      var         The variable, which must outlive the ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it was mapped
 *             - `false` the ORM does not exist, or the field is mapped already
 */
native bool:orm_addvar_int(ORM:id, &var, const columnname[]);

/**
 * @brief      Map a float variable to a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      var         The variable, which must outlive the ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it was mapped
 *             - `false` the ORM does not exist, or the field is mapped already
 */
native bool:orm_addvar_float(ORM:id, &Float:var, const columnname[]);

/**
 * @brief      Map a string variable to a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      var         The variable, which must outlive the ORM.
 * @param      var_maxlen  Size of the variable.
 * @param      columnname  The field.
 *
 * @return     - `true` it was mapped
 *             - `false` the ORM does not exist, the size is not valid, or the field is mapped already
 */
native bool:orm_addvar_string(ORM:id, var[], var_maxlen, const columnname[]);

/**
 * @brief      Set every variable of an ORM, the key included, to `0` or an empty string.
 *
 * @param      id  The ORM.
 *
 * @return     - `true` they were cleared
 *             - `false` the ORM does not exist
 */
native bool:orm_clear_vars(ORM:id);

/**
 * @brief      Forget the variable of a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it was forgotten
 *             - `false` the ORM does not exist, or the field is not mapped
 */
native bool:orm_delvar(ORM:id, const columnname[]);

/**
 * @brief      Make the variable of a field the key of an ORM. A key set before goes back to the
 *             variables.
 *
 * @param      id          The ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it is the key
 *             - `false` the ORM does not exist, or the field is not mapped
 */
native bool:orm_setkey(ORM:id, const columnname[]);

/**
 * @brief      Start a query built a piece at a time.
 *
 * A statement made of parts that grow together, such as the rows of several tables, keeps each part
 * in a builder of its own and joins them with `%Q`.
 *
 * @param      handle  Handle whose escaping is used and which runs it.
 * @param      text    The first piece, formatted with the values after it, or taken as it is
 *                     without any.
 * @param      ...     The values of the piece.
 *
 * @return     - the builder
 *             - `MYSQL_INVALID_BUILDER` the handle does not exist, or the format is not valid
 */
native Builder:mysql_builder_create(MySQL:handle, const text[] = "", MYSQL_TAGS:...);

/**
 * @brief      Add a piece to a built query.
 *
 * @param      builder  The builder.
 * @param      text     The piece, formatted with the values after it, or taken as it is without
 *                      any.
 * @param      ...      The values of the piece.
 *
 * @return     - `true` it was added
 *             - `false` the builder does not exist, or the format is not valid, and nothing is added
 */
native bool:mysql_builder_append(Builder:builder, const text[], MYSQL_TAGS:...);

/**
 * @brief      Remove characters from the end of a built query, as the last comma of a list.
 *
 * @param      builder     The builder.
 * @param      characters  How many characters.
 *
 * @return     - `true` they were removed
 *             - `false` the builder does not exist
 */
native bool:mysql_builder_trim(Builder:builder, characters);

/**
 * @brief      The length of a built query.
 *
 * @param      builder  The builder.
 *
 * @return     - the length
 *             - `-1` the builder does not exist
 */
native mysql_builder_length(Builder:builder);

/**
 * @brief      Empty a built query to build another with the same builder.
 *
 * @param      builder  The builder.
 *
 * @return     - `true` it was emptied
 *             - `false` the builder does not exist
 */
native bool:mysql_builder_clear(Builder:builder);

/**
 * @brief      Forget a built query without sending it.
 *
 * @param      builder  The builder.
 *
 * @return     - `true` it was forgotten
 *             - `false` it does not exist
 */
native bool:mysql_builder_destroy(Builder:builder);

/**
 * @brief      Send a built query after the queries sent before it, call a public when it is done, and
 *             forget the builder.
 *
 * @param      builder   The builder.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the builder does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:mysql_builder_tquery(Builder:builder, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Send a built query that any connection of the pool runs, call a public when it is done,
 *             and forget the builder.
 *
 * @param      builder   The builder.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the builder does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:mysql_builder_pquery(Builder:builder, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Run a built query and wait for it, as `mysql_query` does, and forget the builder.
 *
 * @param      builder    The builder.
 * @param      use_cache  Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:mysql_builder_query(Builder:builder, bool:use_cache = true);

/**
 * @brief      Prepare a statement, with a specifier for each value.
 *
 * It is sent to the server once and then run with values that are never escaped or parsed again.
 * `%i`, `%d` and `%x` take an integer, `%u` an unsigned one, `%f` a float, `%s`, `%e`, `%q` and `%j`
 * a string, bound as it is, and `%Q` the text of a builder. It runs on the connection of the handle
 * that runs ordered queries, and is prepared again when the connection is lost or the tables change.
 *
 * @param      handle  Handle to run it through.
 * @param      query   The statement, as `INSERT INTO items (uuid, slot) VALUES (%q, %i)`.
 *
 * @return     - the statement
 *             - `MYSQL_INVALID_STATEMENT` the handle does not exist, or a specifier is not valid
 */
native Statement:mysql_stmt_prepare(MySQL:handle, const query[]);

/**
 * @brief      Run a statement once, after the queries sent before it, and call a public when it is
 *             done.
 *
 * The values of the public come first, as many as `format` has letters, then the values of the
 * statement.
 *
 * @param      statement  The statement.
 * @param      callback   Public to call, or `""`.
 * @param      format     Letters of the values the public receives, or `""`.
 * @param      ...        The values of the public, then those of the statement.
 *
 * @return     - `true` it was sent
 *             - `false` the statement does not exist, the callback is not a public of the script, the
 *               values do not match, or a limit of the handle refused it
 */
native bool:mysql_stmt_execute(Statement:statement, const callback[], const format[], MYSQL_TAGS:...);

/**
 * @brief      Run a statement once and wait for it, as `mysql_query` does.
 *
 * @param      statement  The statement.
 * @param      use_cache  Whether to keep its result.
 * @param      ...        The values of the statement.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:mysql_stmt_query(Statement:statement, bool:use_cache, MYSQL_TAGS:...);

/**
 * @brief      Close a statement after what was sent before it, and forget its batches.
 *
 * @param      statement  The statement.
 *
 * @return     - `true` it was closed
 *             - `false` it does not exist
 */
native bool:mysql_stmt_close(Statement:statement);

/**
 * @brief      Start a batch of rows for a statement.
 *
 * On MariaDB 10.2 or later the rows go to the server as arrays in one command, split to fit
 * `max_allowed_packet`, and on other servers they run one by one. A batch sent in more than one
 * command runs in a transaction of its own, unless one is open already.
 *
 * @param      statement  The statement.
 *
 * @return     - the batch
 *             - `MYSQL_INVALID_BATCH` the statement does not exist
 */
native Batch:mysql_batch_create(Statement:statement);

/**
 * @brief      Add a row of values to a batch. The values are copied at once.
 *
 * @param      batch  The batch.
 * @param      ...    A value for each specifier of its statement.
 *
 * @return     - `true` the row was added
 *             - `false` the batch does not exist, or the values do not match its statement
 */
native bool:mysql_batch_add_row(Batch:batch, MYSQL_TAGS:...);

/**
 * @brief      The rows added to a batch.
 *
 * @param      batch  The batch.
 *
 * @return     - the number of rows
 *             - `-1` the batch does not exist
 */
native mysql_batch_rows(Batch:batch);

/**
 * @brief      Send the rows of a batch after the queries sent before it, call a public when they are
 *             done, and forget the batch.
 *
 * Inside the public, `cache_affected_rows` gives the rows of all of them. A batch with no rows is not
 * sent to the server, and its public is still called.
 *
 * @param      batch     The batch.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the batch does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:mysql_batch_execute(Batch:batch, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Send the rows of a batch and wait for them, as `mysql_query` does, and forget the batch.
 *
 * @param      batch      The batch.
 * @param      use_cache  Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:mysql_batch_query(Batch:batch, bool:use_cache = true);

/**
 * @brief      Forget a batch without sending it.
 *
 * @param      batch  The batch.
 *
 * @return     - `true` it was forgotten
 *             - `false` it does not exist
 */
native bool:mysql_batch_destroy(Batch:batch);

/**
 * @brief      Start a transaction, queries and statements that apply all together or not at all.
 *
 * @param      handle  Handle to run it through.
 *
 * @return     - the transaction
 *             - `MYSQL_INVALID_TRANSACTION` the handle does not exist
 */
native Transaction:mysql_transaction_create(MySQL:handle);

/**
 * @brief      Add a query to a transaction.
 *
 * @param      transaction  The transaction.
 * @param      query        The query, formatted with the values after it, or taken as it is without
 *                          any.
 * @param      ...          The values of the query.
 *
 * @return     - `true` it was added
 *             - `false` the transaction does not exist, or the format is not valid
 */
native bool:mysql_transaction_add(Transaction:transaction, const query[], MYSQL_TAGS:...);

/**
 * @brief      Add a run of a statement to a transaction.
 *
 * @param      transaction  The transaction.
 * @param      statement    A statement of the same handle.
 * @param      ...          The values of the statement.
 *
 * @return     - `true` it was added
 *             - `false` the transaction or the statement does not exist, the statement belongs to
 *               another handle, or the values do not match it
 */
native bool:mysql_transaction_add_stmt(Transaction:transaction, Statement:statement, MYSQL_TAGS:...);

/**
 * @brief      The queries and statements added to a transaction.
 *
 * @param      transaction  The transaction.
 *
 * @return     - the number of them
 *             - `-1` the transaction does not exist
 */
native mysql_transaction_steps(Transaction:transaction);

/**
 * @brief      Run a transaction after the queries sent before it, call a public when it is done, and
 *             forget it.
 *
 * Its steps run in order on one connection between `START TRANSACTION` and `COMMIT`. When one fails,
 * the rest are not run, everything is rolled back and `OnQueryError` is called with that step. Each
 * step gives a result of the cache, which `cache_set_result` chooses.
 *
 * @param      transaction  The transaction.
 * @param      callback     Public to call, or none.
 * @param      format       Letters of the values the public receives.
 * @param      ...          The values.
 *
 * @return     - `true` it was sent
 *             - `false` the transaction does not exist or is empty, the callback is not a public of the
 *               script, the format does not match the values, or a limit of the handle refused it
 */
native bool:mysql_transaction_execute(Transaction:transaction, const callback[] = "", const format[] = "", {Float, _}:...);

/**
 * @brief      Run a transaction and wait for it, as `mysql_query` does, and forget it.
 *
 * @param      transaction  The transaction.
 * @param      use_cache    Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:mysql_transaction_query(Transaction:transaction, bool:use_cache = true);

/**
 * @brief      Forget a transaction without running it.
 *
 * @param      transaction  The transaction.
 *
 * @return     - `true` it was forgotten
 *             - `false` it does not exist
 */
native bool:mysql_transaction_destroy(Transaction:transaction);

/**
 * @brief      Hash a password with Argon2id on a thread of the plugin, and call a public with the hash.
 *
 * The public takes its values first, then `const hash[]`, as `public OnPasswordHashed(playerid, const
 * hash[])`. An array of `MYSQL_HASH_LENGTH` cells holds it. The costs come from `mysql_argon2_costs`.
 *
 * @param      password  The password.
 * @param      callback  Public to call.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` the work started
 *             - `false` the callback is not a public of the script, or the format does not match the
 *               values
 */
native bool:mysql_hash_argon2(const password[], const callback[], const format[] = "", {Float, _}:...);

/**
 * @brief      Hash a password with bcrypt, as `$2b$`, on a thread of the plugin, and call a public with
 *             the hash.
 *
 * The public takes its values first, then `const hash[]`. Only the first 72 bytes of the password
 * count. The cost comes from `mysql_bcrypt_cost`.
 *
 * @param      password  The password.
 * @param      callback  Public to call.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` the work started
 *             - `false` the callback is not a public of the script, or the format does not match the
 *               values
 */
native bool:mysql_hash_bcrypt(const password[], const callback[], const format[] = "", {Float, _}:...);

/**
 * @brief      Verify a password against an Argon2 or bcrypt hash on a thread of the plugin, and call a
 *             public with whether they match.
 *
 * The public takes its values first, then `bool:match`. A hash that cannot be read never matches,
 * and the reason is logged.
 *
 * @param      password  The password.
 * @param      hash      The hash, from this plugin or any other Argon2 or bcrypt library.
 * @param      callback  Public to call.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` the work started
 *             - `false` the callback is not a public of the script, or the format does not match the
 *               values
 */
native bool:mysql_verify_password(const password[], const hash[], const callback[], const format[] = "", {Float, _}:...);

/**
 * @brief      Set the costs of the Argon2id hashes started after it.
 *
 * @param      memory       Memory, in KiB, from `8192` to `1048576`.
 * @param      iterations   Passes, from `1` to `16`.
 * @param      parallelism  Lanes, from `1` to `8`.
 *
 * @return     - `true` they were set
 *             - `false` a cost is out of range
 */
native bool:mysql_argon2_costs(memory = MYSQL_ARGON2_MEMORY, iterations = MYSQL_ARGON2_ITERATIONS, parallelism = MYSQL_ARGON2_PARALLELISM);

/**
 * @brief      Set the cost of the bcrypt hashes started after it.
 *
 * @param      cost  Cost, from `4` to `20`, each step doubling the time.
 *
 * @return     - `true` it was set
 *             - `false` it is out of range
 */
native bool:mysql_bcrypt_cost(cost = MYSQL_BCRYPT_COST);

/**
 * The natives above under open.mp names. Each calls the same native as its snake_case
 * name.
 */

/**
 * @brief      Connect to a database.
 *
 * The connection is made before the native returns. When it fails, the handle is still given,
 * `MySQL_GetErrorNumber` tells why, and every query tries to connect again, half a second after the first
 * failure and twice as long after each next one, up to five seconds. Unless
 * `DUPLICATE_CONNECTIONS` is set, the same server, account and database give the handle opened
 * already.
 *
 * @param      host       Name or address of the server.
 * @param      user       Account to log in with.
 * @param      password   Password of the account.
 * @param      database   Database the queries use.
 * @param      option_id  Options from `MySQL_CreateOptions`, or none.
 *
 * @return     - the handle
 *             - `MYSQL_INVALID_HANDLE` the options do not exist
 */
native MySQL:MySQL_Connect(const host[], const user[], const password[], const database[], MySQLOpt:option_id = MYSQL_INVALID_OPTIONS) = mysql_connect;

/**
 * @brief      Connect to a database with the settings of a file.
 *
 * The file has a `key = value` setting on each line: `hostname`,
 * `username`, `password`, `database`, `server_port`, `auto_reconnect`, `multi_statements`,
 * `pool_size`, `ssl_enable`, `ssl_key_file`, `ssl_cert_file`, `ssl_ca_file`, `ssl_ca_path` and
 * `ssl_cipher`, and the lower case names of the other `E_MYSQL_OPTION` values. A value takes
 * `${NAME}` from the environment of the server, as `password = ${MYSQL_PASSWORD}`.
 *
 * @param      file_name  Path of the file. A relative path is looked for in `scriptfiles` first,
 *                        then from the folder of the server.
 *
 * @return     - the handle
 *             - `MYSQL_INVALID_HANDLE` the file cannot be read or has a setting that is not valid
 */
native MySQL:MySQL_ConnectFile(const file_name[] = "mysql.ini") = mysql_connect_file;

/**
 * @brief      Close a handle after the queries it is running.
 *
 * It stays open while another script that connected with the same settings has it.
 *
 * @param      handle  The handle.
 *
 * @return     - `true` it was closed, or left to the other scripts
 *             - `false` it does not exist
 */
native bool:MySQL_Close(MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_close;

/**
 * @brief      The queries of a handle that are waiting or running.
 *
 * @param      handle  The handle.
 *
 * @return     - the number of queries
 *             - `-1` the handle does not exist
 */
native MySQL_GetUnprocessedQueries(MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_unprocessed_queries;

/**
 * @brief      Set an option of the plugin.
 *
 * @param      type   `DUPLICATE_CONNECTIONS` lets `MySQL_Connect` open a second handle with the same
 *                    settings, and `DUPLICATE_CONNECTION_WARNING` logs when it gives one again.
 * @param      value  `true` or `false`.
 *
 * @return     - `true` it was set
 *             - `false` the option does not exist
 */
native bool:MySQL_SetGlobalOption(E_MYSQL_GLOBAL_OPTION:type, value) = mysql_global_options;

/**
 * @brief      Create a set of options for `MySQL_Connect`.
 *
 * @return     The options, with every setting at its default.
 */
native MySQLOpt:MySQL_CreateOptions() = mysql_init_options;

/**
 * @brief      Set an option of a set.
 *
 * `AUTO_RECONNECT` is always on. `POOL_SIZE` is the connections of `MySQL_ParallelQuery`, `4` by default,
 * from `0` to `32`. `CHARSET` is the character set, `latin1` by default, the code page of the game.
 * `SSL_ENABLE` requires TLS, and `SSL_VERIFY` also verifies the certificate of the server against
 * `SSL_CA_FILE` or `SSL_CA_PATH`. `SSL_FINGERPRINT` requires the certificate of the server to have
 * that SHA1 to SHA512 fingerprint. `TLS_VERSION` holds the versions allowed, as `TLSv1.2,TLSv1.3`,
 * and `SSL_CIPHER` the ciphers of TLS 1.2 by their OpenSSL names. On Windows only one of the two can
 * be set. `CONNECT_TIMEOUT`, `READ_TIMEOUT` and `WRITE_TIMEOUT` are seconds, and `SLOW_QUERY` the
 * milliseconds from which a query is logged. `MAX_QUERY_LENGTH`, `MAX_PENDING` and
 * `MAX_QUERIES_PER_SECOND` refuse queries past them, and `0` sets no limit. `ERROR_CALLBACK` calls
 * the public of a failed query too, after `OnQueryError`.
 *
 * @param      option_id  The options.
 * @param      type       The option.
 * @param      ...        Its value, an integer, a bool or a string.
 *
 * @return     - `true` it was set
 *             - `false` the options or the option do not exist, or the value is not valid
 */
native bool:MySQL_SetOption(MySQLOpt:option_id, E_MYSQL_OPTION:type, ...) = mysql_set_option;

/**
 * @brief      Choose what the plugin logs.
 *
 * `ERROR` logs failed queries, `WARNING` refused queries, slow queries, missing fields and natives
 * given values that are not valid, `INFO` connections, and `DEBUG` every query with its time.
 *
 * @param      loglevel  The levels, joined with `|`.
 *
 * @return     `true`
 */
native bool:MySQL_SetLogLevel(E_LOGLEVEL:loglevel = ERROR | WARNING) = mysql_log;

/**
 * @brief      The error of the last query of a handle given to the script, or of its connection.
 *
 * Inside the public of a query with `ERROR_CALLBACK`, it is the error of that query.
 *
 * @param      handle  The handle.
 *
 * @return     - the error number of MySQL
 *             - `0` there was no error
 *             - `-1` the handle does not exist
 */
native MySQL_GetErrorNumber(MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_errno;

/**
 * @brief      The message of the error `MySQL_GetErrorNumber` gives.
 *
 * @param      destination  Array for the message.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` it was written
 *             - `false` the handle does not exist
 */
native bool:MySQL_GetError(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_error;

/**
 * @brief      Escape a string for a string literal.
 *
 * @param      source       The string.
 * @param      destination  Array for the escaped string.
 * @param      max_len      Size of the array.
 * @param      handle       Handle whose escaping is used.
 *
 * @return     - the length of the escaped string
 *             - `-1` it does not fit, and the array is left as it was, or the handle is not connected
 */
native MySQL_EscapeString(const source[], destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_escape_string;

/**
 * @brief      Format a query into an array.
 *
 * @param      handle   Handle whose escaping is used.
 * @param      output   Array for the query.
 * @param      max_len  Size of the array.
 * @param      format   The query, formatted with the values after it.
 * @param      ...      The values of the query, formatted into it.
 *
 * @return     - the length of the query
 *             - `0` it does not fit, and the array is left empty, or the format is not valid
 */
native MySQL_Format(MySQL:handle, output[], max_len, const format[], MYSQL_TAGS:...) = mysql_format;

/**
 * @brief      Change the character set of a handle, for the queries sent after it.
 *
 * @param      charset  The character set, as `utf8mb4`.
 * @param      handle   The handle.
 *
 * @return     - `true` it was changed
 *             - `false` the handle does not exist, or the character set cannot be escaped safely
 */
native bool:MySQL_SetCharset(const charset[], MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_set_charset;

/**
 * @brief      The character set of a handle.
 *
 * @param      destination  Array for the name.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` it was written
 *             - `false` the handle does not exist
 */
native bool:MySQL_GetCharset(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_get_charset;

/**
 * @brief      The status line of the server, waiting for the queries sent before it.
 *
 * @param      destination  Array for the status.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` it was written
 *             - `false` the handle does not exist, or the server did not answer
 */
native bool:MySQL_GetStatus(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_stat;

/**
 * @brief      Whether the connection of a handle that runs ordered queries is open.
 *
 * @param      handle  The handle.
 *
 * @return     - `true` it is open
 *             - `false` it is not, or the handle does not exist
 */
native bool:MySQL_IsConnected(MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_is_connected;

/**
 * @brief      The TLS version and cipher of the connection of a handle that runs ordered queries.
 *
 * @param      destination  Array for them, as `TLSv1.3 TLS_AES_256_GCM_SHA384`.
 * @param      max_len      Size of the array.
 * @param      handle       The handle.
 *
 * @return     - `true` the connection uses TLS
 *             - `false` it does not, it is not open, or the handle does not exist
 */
native bool:MySQL_GetTLS(destination[], max_len = sizeof (destination), MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_get_tls;

/**
 * @brief      What a handle ran since it was opened.
 *
 * @param      sent     Variable for the queries sent.
 * @param      failed   Variable for the queries that failed.
 * @param      average  Variable for the milliseconds a query took on average.
 * @param      longest  Variable for the milliseconds of the longest query.
 * @param      handle   The handle.
 *
 * @return     - `true` they were written
 *             - `false` the handle does not exist
 */
native bool:MySQL_GetStats(&sent, &failed, &Float:average, &Float:longest, MySQL:handle = MYSQL_DEFAULT_HANDLE) = mysql_stats;

/**
 * @brief      Send a query that runs after the queries sent before it, and call a public when it is
 *             done.
 *
 * @param      handle    Handle to send it through.
 * @param      query     The query.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:MySQL_ThreadedQuery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {Float, _}:...) = mysql_tquery;

/**
 * @brief      Send a query that any connection of the pool runs, out of order with the rest, and call a
 *             public when it is done.
 *
 * Without a pool it runs in order, as `MySQL_ThreadedQuery` does.
 *
 * @param      handle    Handle to send it through.
 * @param      query     The query.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:MySQL_ParallelQuery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {Float, _}:...) = mysql_pquery;

/**
 * @brief      Run a query and wait for it, after the queries sent before it.
 *
 * The server stops while it waits, so it suits the tables made at start up. A saved result is the
 * active cache until another one is chosen, and stays until `Cache_Delete`.
 *
 * @param      handle     Handle to run it through.
 * @param      query      The query, formatted with the values after it, or run as it is without
 *                        any.
 * @param      use_cache  Whether to keep its result.
 * @param      ...        The values of the query.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:MySQL_Query(MySQL:handle, const query[], bool:use_cache = true, MYSQL_TAGS:...) = mysql_query_format;

/**
 * @brief      Send a query that needs no answer, after the queries sent before it.
 *
 * @param      handle  Handle to send it through.
 * @param      query   The query, formatted with the values after it, or sent as it is without any.
 * @param      ...     The values of the query.
 *
 * @return     - `true` it was sent
 *             - `false` the handle does not exist, the format is not valid, or a limit of the handle
 *               refused it
 */
native bool:MySQL_SendQuery(MySQL:handle, const query[], MYSQL_TAGS:...) = mysql_send;

/**
 * @brief      Send the queries of a file in `scriptfiles`, one after another, and call a public when
 *             they are done.
 *
 * The queries are split at semicolons outside quotes and comments, or at what a `DELIMITER` line
 * sets. They stop at the first that fails. Each query gives a result of the cache, which
 * `Cache_SetResult` chooses.
 *
 * @param      handle     Handle to send them through.
 * @param      file_path  Path of the file inside `scriptfiles`.
 * @param      callback   Public to call, or none.
 * @param      format     Letters of the values the public receives.
 * @param      ...        The values.
 *
 * @return     - `true` they were sent
 *             - `false` the handle does not exist, the file cannot be read or has no query, the
 *               callback is not a public of the script, or the format does not match the values
 */
native bool:MySQL_ThreadedQueryFile(MySQL:handle, const file_path[], const callback[] = "", const format[] = "", {Float, _}:...) = mysql_tquery_file;

/**
 * @brief      Run the queries of a file in `scriptfiles` and wait for them.
 *
 * @param      handle     Handle to run them through.
 * @param      file_path  Path of the file inside `scriptfiles`.
 * @param      use_cache  Whether to keep their results.
 *
 * @return     - the results
 *             - `MYSQL_INVALID_CACHE` one failed, or `use_cache` is `false`
 */
native Cache:MySQL_QueryFile(MySQL:handle, const file_path[], bool:use_cache = false) = mysql_query_file;

/**
 * @brief      The rows of the active cache.
 *
 * @param      destination  Variable for the number of rows.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:Cache_GetRowCount(&destination) = cache_get_row_count;

/**
 * @brief      The fields of the active cache.
 *
 * @param      destination  Variable for the number of fields.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:Cache_GetFieldCount(&destination) = cache_get_field_count;

/**
 * @brief      The results of the active cache, one for each statement that ran.
 *
 * @param      destination  Variable for the number of results.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:Cache_GetResultCount(&destination) = cache_get_result_count;

/**
 * @brief      The name of a field of the active cache.
 *
 * @param      field_index  The field, from `0`.
 * @param      destination  Array for the name.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the field does not exist
 */
native bool:Cache_GetFieldName(field_index, destination[], max_len = sizeof (destination)) = cache_get_field_name;

/**
 * @brief      The type of a field of the active cache.
 *
 * @param      field_index  The field, from `0`.
 *
 * @return     - the type
 *             - `MYSQL_TYPE_INVALID` no cache is active, or the field does not exist
 */
native E_MYSQL_FIELD_TYPE:Cache_GetFieldType(field_index) = cache_get_field_type;

/**
 * @brief      The index of a field of the active cache.
 *
 * @param      column_name  The name of the field, in any case.
 *
 * @return     - the field, from `0`
 *             - `-1` no cache is active, or the field does not exist
 */
native Cache_GetFieldIndex(const column_name[]) = cache_get_field_index;

/**
 * @brief      Choose the result of the active cache that is read.
 *
 * @param      result_index  The result, from `0`.
 *
 * @return     - `true` it was chosen
 *             - `false` no cache is active, or the result does not exist
 */
native bool:Cache_SetResult(result_index) = cache_set_result;

#define Cache_CountRows cache_num_rows

#define Cache_CountFields cache_num_fields

#define Cache_CountResults cache_num_results

/**
 * @brief      Read a cell of the active cache as a string, by the index of its field.
 *
 * A NULL cell reads as `NULL`.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Array for the value.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:Cache_GetValueIndex(row_idx, column_idx, destination[], max_len = sizeof (destination)) = cache_get_value_index;

/**
 * @brief      Read a cell of the active cache as an integer, by the index of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:Cache_GetValueIndexInt(row_idx, column_idx, &destination) = cache_get_value_index_int;

/**
 * @brief      Read a cell of the active cache as a float, by the index of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:Cache_GetValueIndexFloat(row_idx, column_idx, &Float:destination) = cache_get_value_index_float;

/**
 * @brief      Read a cell of the active cache as a bool, by the index of its field.
 *
 * `true` and any number but `0` are true.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:Cache_GetValueIndexBool(row_idx, column_idx, &bool:destination) = cache_get_value_index_bool;

/**
 * @brief      Whether a cell of the active cache is NULL, by the index of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 * @param      destination  Variable for the answer.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:Cache_IsValueIndexNull(row_idx, column_idx, &bool:destination) = cache_is_value_index_null;

/**
 * @brief      The length of a cell of the active cache as a string, by the index of its field, for an
 *             array made to its size.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_idx   The field, from `0`.
 *
 * @return     - the characters of the string, without its end
 *             - `-1` no cache is active, the row or field does not exist, or the cell is NULL
 */
native Cache_GetValueIndexLength(row_idx, column_idx) = cache_get_value_index_length;

/**
 * @brief      Read a cell of the active cache as a string, by the name of its field.
 *
 * A NULL cell reads as `NULL`.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Array for the value.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:Cache_GetValueName(row_idx, const column_name[], destination[], max_len = sizeof (destination)) = cache_get_value_name;

/**
 * @brief      Read a cell of the active cache as an integer, by the name of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:Cache_GetValueNameInt(row_idx, const column_name[], &destination) = cache_get_value_name_int;

/**
 * @brief      Read a cell of the active cache as a float, by the name of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:Cache_GetValueNameFloat(row_idx, const column_name[], &Float:destination) = cache_get_value_name_float;

/**
 * @brief      Read a cell of the active cache as a bool, by the name of its field.
 *
 * `true` and any number but `0` are true.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the value, left as it was when the cell is not read.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, the row or field does not exist, or the cell is NULL
 */
native bool:Cache_GetValueNameBool(row_idx, const column_name[], &bool:destination) = cache_get_value_name_bool;

/**
 * @brief      Whether a cell of the active cache is NULL, by the name of its field.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 * @param      destination  Variable for the answer.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active, or the row or field does not exist
 */
native bool:Cache_IsValueNameNull(row_idx, const column_name[], &bool:destination) = cache_is_value_name_null;

/**
 * @brief      The length of a cell of the active cache as a string, by the name of its field, for an
 *             array made to its size.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field, in any case.
 *
 * @return     - the characters of the string, without its end
 *             - `-1` no cache is active, the row or field does not exist, or the cell is NULL
 */
native Cache_GetValueNameLength(row_idx, const column_name[]) = cache_get_value_name_length;

/**
 * @brief      Read the fields of a row of the active cache, in order, into variables.
 *
 * Each letter of `format` reads the next field: `i` or `d` an integer, `f` a float, `b` a bool and
 * `s[32]` a string with the size of its array. `-` skips a field. A NULL cell reads as `0` or as an
 * empty string.
 *
 *     cache_get_row(row, "s[37]is[64]f", uuid, slot, name, price);
 *
 * @param      row_idx  The row, from `0`.
 * @param      format   The fields to read.
 * @param      ...      The variables.
 *
 * @return     How many fields were read.
 */
native Cache_GetRow(row_idx, const format[], {Float, _}:...) = cache_get_row;

/**
 * @brief      Keep the active cache after its public returns.
 *
 * @return     - the saved cache, which `Cache_SetActive` reads again and `Cache_Delete` frees
 *             - `MYSQL_INVALID_CACHE` no cache is active
 */
native Cache:Cache_Save() = cache_save;

/**
 * @brief      Free a saved cache. When it is active, the one active before it is active again, as the
 *             answer of the public that runs.
 *
 * @param      cache_id  The cache.
 *
 * @return     - `true` it was freed
 *             - `false` it does not exist
 */
native bool:Cache_Delete(Cache:cache_id) = cache_delete;

/**
 * @brief      Make a saved cache the active one, until the public that runs returns, or until another is
 *             chosen.
 *
 * @param      cache_id  The cache.
 *
 * @return     - `true` it is active
 *             - `false` it does not exist
 */
native bool:Cache_SetActive(Cache:cache_id) = cache_set_active;

/**
 * @brief      Leave no cache active.
 *
 * @return     `true`
 */
native bool:Cache_UnsetActive() = cache_unset_active;

/**
 * @brief      Whether a cache is active.
 *
 * @return     - `true` one is active
 *             - `false` none is
 */
native bool:Cache_IsAnyActive() = cache_is_any_active;

/**
 * @brief      Whether a saved cache exists.
 *
 * @param      cache_id  The cache.
 *
 * @return     - `true` it exists
 *             - `false` it does not
 */
native bool:Cache_IsValid(Cache:cache_id) = cache_is_valid;

/**
 * @brief      The rows the query of the active cache changed.
 *
 * @return     - the number of rows
 *             - `-1` no cache is active
 */
native Cache_GetAffectedRows() = cache_affected_rows;

/**
 * @brief      The value an `AUTO_INCREMENT` column took in the query of the active cache.
 *
 * @return     - the value
 *             - `0` the query inserted no such value
 *             - `-1` no cache is active
 */
native Cache_GetInsertID() = cache_insert_id;

/**
 * @brief      The warnings the query of the active cache raised.
 *
 * @return     - the number of warnings
 *             - `-1` no cache is active
 */
native Cache_GetWarningCount() = cache_warning_count;

/**
 * @brief      The time the query of the active cache took to run.
 *
 * @param      unit  `MILLISECONDS` or `MICROSECONDS`.
 *
 * @return     - the time
 *             - `-1` no cache is active
 */
native Cache_GetQueryExecutionTime(E_MYSQL_EXECTIME_UNIT:unit = MICROSECONDS) = cache_get_query_exec_time;

/**
 * @brief      The text of the query of the active cache.
 *
 * @param      destination  Array for the query.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` no cache is active
 */
native bool:Cache_GetQueryString(destination[], max_len = sizeof (destination)) = cache_get_query_string;

/**
 * @brief      The error of the query of the active cache, as inside the public of a failed query on a
 *             handle with `ERROR_CALLBACK`.
 *
 * @return     - the error number of MySQL
 *             - `0` the query ran
 *             - `-1` no cache is active
 */
native Cache_GetErrorNumber() = cache_get_errno;

/**
 * @brief      The type of a value inside a JSON cell of the active cache.
 *
 * A JSON cell is parsed the first time it is read. A key is a member of the top object, or a JSON
 * Pointer when it starts with a slash, as `/position/0`. With the `latin1` character set, keys and
 * strings are in the code page of the game.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 *
 * @return     - the type
 *             - `MYSQL_JSON_NONE` the cell, the key or the JSON is missing
 */
native E_MYSQL_JSON_TYPE:Cache_GetJSONType(row_idx, const column_name[], const key[] = "") = cache_get_json_type;

/**
 * @brief      The members of an object or the items of an array inside a JSON cell of the active cache.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 *
 * @return     - the number of members or items
 *             - `0` the value is no object nor array, or it is missing
 */
native Cache_GetJSONCount(row_idx, const column_name[], const key[] = "") = cache_get_json_count;

/**
 * @brief      The name of a member of an object inside a JSON cell of the active cache, by its position.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      index        The position of the member, from `0`.
 * @param      destination  Array for the name.
 * @param      max_len      Size of the array.
 * @param      path         The key of the object, or `""` for the whole cell.
 *
 * @return     - `true` it was written
 *             - `false` the value is no object, or it has no such member
 */
native bool:Cache_GetJSONKey(row_idx, const column_name[], index, destination[], max_len = sizeof (destination), const path[] = "") = cache_get_json_key;

/**
 * @brief      Read a value inside a JSON cell of the active cache as a string. Objects and arrays read
 *             as their JSON.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Array for the value.
 * @param      max_len      Size of the array.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing or JSON null, and the array is left as it was
 */
native bool:Cache_GetJSONValue(row_idx, const column_name[], const key[], destination[], max_len = sizeof (destination)) = cache_get_json_value;

/**
 * @brief      Read a value inside a JSON cell of the active cache as an integer.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Variable for the value, left as it was when it is not read.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing, or is no number, bool nor string
 */
native bool:Cache_GetJSONInt(row_idx, const column_name[], const key[], &destination) = cache_get_json_int;

/**
 * @brief      Read a value inside a JSON cell of the active cache as a float.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Variable for the value, left as it was when it is not read.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing, or is no number, bool nor string
 */
native bool:Cache_GetJSONFloat(row_idx, const column_name[], const key[], &Float:destination) = cache_get_json_float;

/**
 * @brief      Read a value inside a JSON cell of the active cache as a bool.
 *
 * @param      row_idx      The row, from `0`.
 * @param      column_name  The name of the field.
 * @param      key          The key, or `""` for the whole cell.
 * @param      destination  Variable for the value, left as it was when it is not read.
 *
 * @return     - `true` it was written
 *             - `false` the value is missing, or is no number, bool nor string
 */
native bool:Cache_GetJSONBool(row_idx, const column_name[], const key[], &bool:destination) = cache_get_json_bool;

/**
 * @brief      Create an ORM, a row of a table mapped to variables of the script.
 *
 * @param      table   The table.
 * @param      handle  Handle its queries go through.
 *
 * @return     - the ORM
 *             - `MYSQL_INVALID_ORM` the handle does not exist, or the table has no name
 */
native ORM:ORM_Create(const table[], MySQL:handle = MYSQL_DEFAULT_HANDLE) = orm_create;

/**
 * @brief      Destroy an ORM.
 *
 * @param      id  The ORM.
 *
 * @return     - `true` it was destroyed
 *             - `false` it does not exist
 */
native bool:ORM_Destroy(ORM:id) = orm_destroy;

/**
 * @brief      The outcome of the last `ORM_Select` of an ORM.
 *
 * @param      id  The ORM.
 *
 * @return     - `ERROR_OK` a row was read, or the last query was no select
 *             - `ERROR_NO_DATA` no row has the key
 *             - `ERROR_INVALID` the ORM does not exist
 */
native E_ORM_ERROR:ORM_GetError(ORM:id) = orm_errno;

/**
 * @brief      Write a row of the active cache into the variables of an ORM, the key included, by the
 *             names of their fields.
 *
 * @param      id          The ORM.
 * @param      row_idx     The row, from `0`.
 * @param      result_idx  The result, from `0`.
 *
 * @return     - `true` it was written
 *             - `false` the ORM does not exist, no cache is active, or the row does not exist
 */
native bool:ORM_ApplyCache(ORM:id, row_idx, result_idx = 0) = orm_apply_cache;

/**
 * @brief      Read the row with the key of an ORM into its variables, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:ORM_Select(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_select;

/**
 * @brief      Write the variables of an ORM into the row with its key, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:ORM_Update(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_update;

/**
 * @brief      Insert the variables of an ORM as a new row, set an integer key to the new
 *             `AUTO_INCREMENT` value, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:ORM_Insert(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_insert;

/**
 * @brief      Delete the row with the key of an ORM, then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key, the callback is not a public of the
 *               script, or the format does not match the values
 */
native bool:ORM_Delete(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_delete;

/**
 * @brief      Read the row with the key of an ORM into its variables, as `ORM_Select` does.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:ORM_Load(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_select;

/**
 * @brief      Update the row of an ORM when its key is set, or insert one when the key is `0` or empty,
 *             then call a public.
 *
 * @param      id        The ORM.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the ORM does not exist, it has no key or no variables, the callback is not a
 *               public of the script, or the format does not match the values
 */
native bool:ORM_Save(ORM:id, const callback[] = "", const format[] = "", {Float, _}:...) = orm_save;

/**
 * @brief      Map an integer variable to a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      var         The variable, which must outlive the ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it was mapped
 *             - `false` the ORM does not exist, or the field is mapped already
 */
native bool:ORM_AddVariableInt(ORM:id, &var, const columnname[]) = orm_addvar_int;

/**
 * @brief      Map a float variable to a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      var         The variable, which must outlive the ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it was mapped
 *             - `false` the ORM does not exist, or the field is mapped already
 */
native bool:ORM_AddVariableFloat(ORM:id, &Float:var, const columnname[]) = orm_addvar_float;

/**
 * @brief      Map a string variable to a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      var         The variable, which must outlive the ORM.
 * @param      var_maxlen  Size of the variable.
 * @param      columnname  The field.
 *
 * @return     - `true` it was mapped
 *             - `false` the ORM does not exist, the size is not valid, or the field is mapped already
 */
native bool:ORM_AddVariableString(ORM:id, var[], var_maxlen, const columnname[]) = orm_addvar_string;

/**
 * @brief      Set every variable of an ORM, the key included, to `0` or an empty string.
 *
 * @param      id  The ORM.
 *
 * @return     - `true` they were cleared
 *             - `false` the ORM does not exist
 */
native bool:ORM_ClearVariables(ORM:id) = orm_clear_vars;

/**
 * @brief      Forget the variable of a field of an ORM.
 *
 * @param      id          The ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it was forgotten
 *             - `false` the ORM does not exist, or the field is not mapped
 */
native bool:ORM_RemoveVariable(ORM:id, const columnname[]) = orm_delvar;

/**
 * @brief      Make the variable of a field the key of an ORM. A key set before goes back to the
 *             variables.
 *
 * @param      id          The ORM.
 * @param      columnname  The field.
 *
 * @return     - `true` it is the key
 *             - `false` the ORM does not exist, or the field is not mapped
 */
native bool:ORM_SetKey(ORM:id, const columnname[]) = orm_setkey;

/**
 * @brief      Start a query built a piece at a time.
 *
 * A statement made of parts that grow together, such as the rows of several tables, keeps each part
 * in a builder of its own and joins them with `%Q`.
 *
 * @param      handle  Handle whose escaping is used and which runs it.
 * @param      text    The first piece, formatted with the values after it, or taken as it is
 *                     without any.
 * @param      ...     The values of the piece.
 *
 * @return     - the builder
 *             - `MYSQL_INVALID_BUILDER` the handle does not exist, or the format is not valid
 */
native Builder:MySQL_CreateBuilder(MySQL:handle, const text[] = "", MYSQL_TAGS:...) = mysql_builder_create;

/**
 * @brief      Add a piece to a built query.
 *
 * @param      builder  The builder.
 * @param      text     The piece, formatted with the values after it, or taken as it is without
 *                      any.
 * @param      ...      The values of the piece.
 *
 * @return     - `true` it was added
 *             - `false` the builder does not exist, or the format is not valid, and nothing is added
 */
native bool:MySQL_AppendBuilder(Builder:builder, const text[], MYSQL_TAGS:...) = mysql_builder_append;

/**
 * @brief      Remove characters from the end of a built query, as the last comma of a list.
 *
 * @param      builder     The builder.
 * @param      characters  How many characters.
 *
 * @return     - `true` they were removed
 *             - `false` the builder does not exist
 */
native bool:MySQL_TrimBuilder(Builder:builder, characters) = mysql_builder_trim;

/**
 * @brief      The length of a built query.
 *
 * @param      builder  The builder.
 *
 * @return     - the length
 *             - `-1` the builder does not exist
 */
native MySQL_GetBuilderLength(Builder:builder) = mysql_builder_length;

/**
 * @brief      Empty a built query to build another with the same builder.
 *
 * @param      builder  The builder.
 *
 * @return     - `true` it was emptied
 *             - `false` the builder does not exist
 */
native bool:MySQL_ClearBuilder(Builder:builder) = mysql_builder_clear;

/**
 * @brief      Forget a built query without sending it.
 *
 * @param      builder  The builder.
 *
 * @return     - `true` it was forgotten
 *             - `false` it does not exist
 */
native bool:MySQL_DestroyBuilder(Builder:builder) = mysql_builder_destroy;

/**
 * @brief      Send a built query after the queries sent before it, call a public when it is done, and
 *             forget the builder.
 *
 * @param      builder   The builder.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the builder does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:MySQL_ThreadedQueryBuilder(Builder:builder, const callback[] = "", const format[] = "", {Float, _}:...) = mysql_builder_tquery;

/**
 * @brief      Send a built query that any connection of the pool runs, call a public when it is done,
 *             and forget the builder.
 *
 * @param      builder   The builder.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the builder does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:MySQL_ParallelQueryBuilder(Builder:builder, const callback[] = "", const format[] = "", {Float, _}:...) = mysql_builder_pquery;

/**
 * @brief      Run a built query and wait for it, as `MySQL_Query` does, and forget the builder.
 *
 * @param      builder    The builder.
 * @param      use_cache  Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:MySQL_QueryBuilder(Builder:builder, bool:use_cache = true) = mysql_builder_query;

/**
 * @brief      Prepare a statement, with a specifier for each value.
 *
 * It is sent to the server once and then run with values that are never escaped or parsed again.
 * `%i`, `%d` and `%x` take an integer, `%u` an unsigned one, `%f` a float, `%s`, `%e`, `%q` and `%j`
 * a string, bound as it is, and `%Q` the text of a builder. It runs on the connection of the handle
 * that runs ordered queries, and is prepared again when the connection is lost or the tables change.
 *
 * @param      handle  Handle to run it through.
 * @param      query   The statement, as `INSERT INTO items (uuid, slot) VALUES (%q, %i)`.
 *
 * @return     - the statement
 *             - `MYSQL_INVALID_STATEMENT` the handle does not exist, or a specifier is not valid
 */
native Statement:MySQL_PrepareStatement(MySQL:handle, const query[]) = mysql_stmt_prepare;

/**
 * @brief      Run a statement once, after the queries sent before it, and call a public when it is
 *             done.
 *
 * The values of the public come first, as many as `format` has letters, then the values of the
 * statement.
 *
 * @param      statement  The statement.
 * @param      callback   Public to call, or `""`.
 * @param      format     Letters of the values the public receives, or `""`.
 * @param      ...        The values of the public, then those of the statement.
 *
 * @return     - `true` it was sent
 *             - `false` the statement does not exist, the callback is not a public of the script, the
 *               values do not match, or a limit of the handle refused it
 */
native bool:MySQL_ExecuteStatement(Statement:statement, const callback[], const format[], MYSQL_TAGS:...) = mysql_stmt_execute;

/**
 * @brief      Run a statement once and wait for it, as `MySQL_Query` does.
 *
 * @param      statement  The statement.
 * @param      use_cache  Whether to keep its result.
 * @param      ...        The values of the statement.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:MySQL_QueryStatement(Statement:statement, bool:use_cache, MYSQL_TAGS:...) = mysql_stmt_query;

/**
 * @brief      Close a statement after what was sent before it, and forget its batches.
 *
 * @param      statement  The statement.
 *
 * @return     - `true` it was closed
 *             - `false` it does not exist
 */
native bool:MySQL_CloseStatement(Statement:statement) = mysql_stmt_close;

/**
 * @brief      Start a batch of rows for a statement.
 *
 * On MariaDB 10.2 or later the rows go to the server as arrays in one command, split to fit
 * `max_allowed_packet`, and on other servers they run one by one. A batch sent in more than one
 * command runs in a transaction of its own, unless one is open already.
 *
 * @param      statement  The statement.
 *
 * @return     - the batch
 *             - `MYSQL_INVALID_BATCH` the statement does not exist
 */
native Batch:MySQL_CreateBatch(Statement:statement) = mysql_batch_create;

/**
 * @brief      Add a row of values to a batch. The values are copied at once.
 *
 * @param      batch  The batch.
 * @param      ...    A value for each specifier of its statement.
 *
 * @return     - `true` the row was added
 *             - `false` the batch does not exist, or the values do not match its statement
 */
native bool:MySQL_AddBatchRow(Batch:batch, MYSQL_TAGS:...) = mysql_batch_add_row;

/**
 * @brief      The rows added to a batch.
 *
 * @param      batch  The batch.
 *
 * @return     - the number of rows
 *             - `-1` the batch does not exist
 */
native MySQL_GetBatchRows(Batch:batch) = mysql_batch_rows;

/**
 * @brief      Send the rows of a batch after the queries sent before it, call a public when they are
 *             done, and forget the batch.
 *
 * Inside the public, `Cache_GetAffectedRows` gives the rows of all of them. A batch with no rows is not
 * sent to the server, and its public is still called.
 *
 * @param      batch     The batch.
 * @param      callback  Public to call, or none.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` it was sent
 *             - `false` the batch does not exist, the callback is not a public of the script, the
 *               format does not match the values, or a limit of the handle refused it
 */
native bool:MySQL_ExecuteBatch(Batch:batch, const callback[] = "", const format[] = "", {Float, _}:...) = mysql_batch_execute;

/**
 * @brief      Send the rows of a batch and wait for them, as `MySQL_Query` does, and forget the batch.
 *
 * @param      batch      The batch.
 * @param      use_cache  Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:MySQL_QueryBatch(Batch:batch, bool:use_cache = true) = mysql_batch_query;

/**
 * @brief      Forget a batch without sending it.
 *
 * @param      batch  The batch.
 *
 * @return     - `true` it was forgotten
 *             - `false` it does not exist
 */
native bool:MySQL_DestroyBatch(Batch:batch) = mysql_batch_destroy;

/**
 * @brief      Start a transaction, queries and statements that apply all together or not at all.
 *
 * @param      handle  Handle to run it through.
 *
 * @return     - the transaction
 *             - `MYSQL_INVALID_TRANSACTION` the handle does not exist
 */
native Transaction:MySQL_CreateTransaction(MySQL:handle) = mysql_transaction_create;

/**
 * @brief      Add a query to a transaction.
 *
 * @param      transaction  The transaction.
 * @param      query        The query, formatted with the values after it, or taken as it is without
 *                          any.
 * @param      ...          The values of the query.
 *
 * @return     - `true` it was added
 *             - `false` the transaction does not exist, or the format is not valid
 */
native bool:MySQL_AddTransactionQuery(Transaction:transaction, const query[], MYSQL_TAGS:...) = mysql_transaction_add;

/**
 * @brief      Add a run of a statement to a transaction.
 *
 * @param      transaction  The transaction.
 * @param      statement    A statement of the same handle.
 * @param      ...          The values of the statement.
 *
 * @return     - `true` it was added
 *             - `false` the transaction or the statement does not exist, the statement belongs to
 *               another handle, or the values do not match it
 */
native bool:MySQL_AddTransactionStatement(Transaction:transaction, Statement:statement, MYSQL_TAGS:...) = mysql_transaction_add_stmt;

/**
 * @brief      The queries and statements added to a transaction.
 *
 * @param      transaction  The transaction.
 *
 * @return     - the number of them
 *             - `-1` the transaction does not exist
 */
native MySQL_GetTransactionSteps(Transaction:transaction) = mysql_transaction_steps;

/**
 * @brief      Run a transaction after the queries sent before it, call a public when it is done, and
 *             forget it.
 *
 * Its steps run in order on one connection between `START TRANSACTION` and `COMMIT`. When one fails,
 * the rest are not run, everything is rolled back and `OnQueryError` is called with that step. Each
 * step gives a result of the cache, which `Cache_SetResult` chooses.
 *
 * @param      transaction  The transaction.
 * @param      callback     Public to call, or none.
 * @param      format       Letters of the values the public receives.
 * @param      ...          The values.
 *
 * @return     - `true` it was sent
 *             - `false` the transaction does not exist or is empty, the callback is not a public of the
 *               script, the format does not match the values, or a limit of the handle refused it
 */
native bool:MySQL_ExecuteTransaction(Transaction:transaction, const callback[] = "", const format[] = "", {Float, _}:...) = mysql_transaction_execute;

/**
 * @brief      Run a transaction and wait for it, as `MySQL_Query` does, and forget it.
 *
 * @param      transaction  The transaction.
 * @param      use_cache    Whether to keep its result.
 *
 * @return     - the result
 *             - `MYSQL_INVALID_CACHE` it failed, or `use_cache` is `false`
 */
native Cache:MySQL_QueryTransaction(Transaction:transaction, bool:use_cache = true) = mysql_transaction_query;

/**
 * @brief      Forget a transaction without running it.
 *
 * @param      transaction  The transaction.
 *
 * @return     - `true` it was forgotten
 *             - `false` it does not exist
 */
native bool:MySQL_DestroyTransaction(Transaction:transaction) = mysql_transaction_destroy;

/**
 * @brief      Hash a password with Argon2id on a thread of the plugin, and call a public with the hash.
 *
 * The public takes its values first, then `const hash[]`, as `public OnPasswordHashed(playerid, const
 * hash[])`. An array of `MYSQL_HASH_LENGTH` cells holds it. The costs come from `MySQL_SetArgon2Costs`.
 *
 * @param      password  The password.
 * @param      callback  Public to call.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` the work started
 *             - `false` the callback is not a public of the script, or the format does not match the
 *               values
 */
native bool:MySQL_HashArgon2(const password[], const callback[], const format[] = "", {Float, _}:...) = mysql_hash_argon2;

/**
 * @brief      Hash a password with bcrypt, as `$2b$`, on a thread of the plugin, and call a public with
 *             the hash.
 *
 * The public takes its values first, then `const hash[]`. Only the first 72 bytes of the password
 * count. The cost comes from `MySQL_SetBcryptCost`.
 *
 * @param      password  The password.
 * @param      callback  Public to call.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` the work started
 *             - `false` the callback is not a public of the script, or the format does not match the
 *               values
 */
native bool:MySQL_HashBcrypt(const password[], const callback[], const format[] = "", {Float, _}:...) = mysql_hash_bcrypt;

/**
 * @brief      Verify a password against an Argon2 or bcrypt hash on a thread of the plugin, and call a
 *             public with whether they match.
 *
 * The public takes its values first, then `bool:match`. A hash that cannot be read never matches,
 * and the reason is logged.
 *
 * @param      password  The password.
 * @param      hash      The hash, from this plugin or any other Argon2 or bcrypt library.
 * @param      callback  Public to call.
 * @param      format    Letters of the values the public receives.
 * @param      ...       The values.
 *
 * @return     - `true` the work started
 *             - `false` the callback is not a public of the script, or the format does not match the
 *               values
 */
native bool:MySQL_VerifyPassword(const password[], const hash[], const callback[], const format[] = "", {Float, _}:...) = mysql_verify_password;

/**
 * @brief      Set the costs of the Argon2id hashes started after it.
 *
 * @param      memory       Memory, in KiB, from `8192` to `1048576`.
 * @param      iterations   Passes, from `1` to `16`.
 * @param      parallelism  Lanes, from `1` to `8`.
 *
 * @return     - `true` they were set
 *             - `false` a cost is out of range
 */
native bool:MySQL_SetArgon2Costs(memory = MYSQL_ARGON2_MEMORY, iterations = MYSQL_ARGON2_ITERATIONS, parallelism = MYSQL_ARGON2_PARALLELISM) = mysql_argon2_costs;

/**
 * @brief      Set the cost of the bcrypt hashes started after it.
 *
 * @param      cost  Cost, from `4` to `20`, each step doubling the time.
 *
 * @return     - `true` it was set
 *             - `false` it is out of range
 */
native bool:MySQL_SetBcryptCost(cost = MYSQL_BCRYPT_COST) = mysql_bcrypt_cost;

/**
 * # Events
 */

/**
 * @brief      A query failed. Its public is not called, unless its handle has `ERROR_CALLBACK`.
 *
 * @param      errorid   Error number of MySQL.
 * @param      error     Message of the error.
 * @param      callback  Public of the query, empty when it has none.
 * @param      query     Start of the query, up to 1024 characters.
 * @param      handle    Handle it was sent through.
 */
forward OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle);
