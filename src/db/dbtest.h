#ifndef DBTEST_H
#define DBTEST_H
typedef struct {
    long insert_ms, search_ms;
    char version[16];
    char error[160]; /* ASCII */
} DbResult;
/* Creates, checks and removes a test database in `dir` ("" or a path ending with ':' or '/').
 * Returns 1 when everything passed. Needs about 64 KB of stack. */
int db_test(const char *dir, DbResult *res);
#endif
