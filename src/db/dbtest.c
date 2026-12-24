/* Is SQLite good enough for the mail index on this machine? Writes 1000 messages in the table
 * layout of StormBOX, then breaks off a transaction and checks that the old state comes back. */
#include "dbtest.h"
#include "sqlite3.h"
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

#define MESSAGES 1000

static const char schema[] =
    "PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL;"
    "CREATE TABLE folders (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE,"
    " uidvalidity INTEGER NOT NULL DEFAULT 0, last_uid INTEGER NOT NULL DEFAULT 0);"
    "CREATE TABLE messages (id INTEGER PRIMARY KEY, folder_id INTEGER NOT NULL REFERENCES folders(id),"
    " uid INTEGER NOT NULL, subject TEXT NOT NULL, from_email TEXT NOT NULL, date_ts INTEGER NOT NULL,"
    " snippet TEXT NOT NULL, unread INTEGER NOT NULL DEFAULT 1, UNIQUE (folder_id, uid));"
    "CREATE INDEX idx_date ON messages(folder_id, date_ts);"
    "INSERT INTO folders(id, name) VALUES (1, 'INBOX');";

static long now_ms(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return (ds.ds_Minute * 60L * TICKS_PER_SECOND + ds.ds_Tick) * (1000 / TICKS_PER_SECOND);
}

static long elapsed(long since)
{
    long d = now_ms() - since;
    return d < 0 ? d + 86400000L : d; /* past midnight */
}

static int fail(DbResult *r, sqlite3 *db, const char *what)
{
    snprintf(r->error, sizeof r->error, "%s: %s", what, db ? sqlite3_errmsg(db) : "-");
    return 0;
}

static long number(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *s;
    long n = -1;

    if (sqlite3_prepare_v2(db, sql, -1, &s, NULL) == SQLITE_OK && sqlite3_step(s) == SQLITE_ROW)
        n = (long)sqlite3_column_int(s, 0);
    sqlite3_finalize(s);
    return n;
}

static int intact(sqlite3 *db)
{
    sqlite3_stmt *s;
    int ok = sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &s, NULL) == SQLITE_OK &&
             sqlite3_step(s) == SQLITE_ROW && !strcmp((const char *)sqlite3_column_text(s, 0), "ok");
    sqlite3_finalize(s);
    return ok;
}

static int copy(const char *from, const char *to)
{
    static char buf[4096];
    BPTR in = Open((STRPTR)from, MODE_OLDFILE), out = 0;
    LONG n = -1;

    if (in && (out = Open((STRPTR)to, MODE_NEWFILE)) != 0)
        while ((n = Read(in, buf, sizeof buf)) > 0)
            if (Write(out, buf, n) != n) {
                n = -1;
                break;
            }
    if (in) Close(in);
    if (out) Close(out);
    return n == 0;
}

static int fill(sqlite3 *db, DbResult *r)
{
    sqlite3_stmt *s;
    int i, rc = SQLITE_DONE;
    char text[80];

    if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "INSERT INTO messages(folder_id, uid, subject, from_email, date_ts, snippet)"
                               " VALUES (1, ?1, ?2, ?3, ?4, ?5)", -1, &s, NULL) != SQLITE_OK)
        return fail(r, db, "INSERT");
    for (i = 1; i <= MESSAGES && rc == SQLITE_DONE; i++) {
        snprintf(text, sizeof text, "Wiadomo\xC5\x9B\xC4\x87 numer %d", i);
        sqlite3_bind_int(s, 1, i);
        sqlite3_bind_text(s, 2, text, -1, SQLITE_TRANSIENT);
        snprintf(text, sizeof text, "nadawca%d@example.org", i % 50);
        sqlite3_bind_text(s, 3, text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(s, 4, (sqlite3_int64)1700000000 + i * 60);
        sqlite3_bind_text(s, 5, "Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87 g\xC4\x99\xC5\x9Bl\xC4\x85 ja\xC5\xBA\xC5\x84", -1, SQLITE_STATIC);
        rc = sqlite3_step(s);
        sqlite3_reset(s);
    }
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE || sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK)
        return fail(r, db, "zapis");
    return 1;
}

int db_test(const char *dir, DbResult *r)
{
    char name[4][200];
    sqlite3 *db = NULL;
    long t;
    int i, ok = 0;

    memset(r, 0, sizeof *r);
    snprintf(r->version, sizeof r->version, "%s", sqlite3_libversion());
    for (i = 0; i < 4; i++) {
        snprintf(name[i], sizeof name[i], "%sstormtest%s", dir, i == 0 ? ".db" : i == 1 ? ".db-journal" : i == 2 ? "2.db" : "2.db-journal");
        DeleteFile((STRPTR)name[i]);
    }

    if (sqlite3_open(name[0], &db) != SQLITE_OK) { fail(r, db, "otwarcie"); goto done; }
    if (sqlite3_exec(db, schema, NULL, NULL, NULL) != SQLITE_OK) { fail(r, db, "tabele"); goto done; }
    t = now_ms();
    if (!fill(db, r)) goto done;
    r->insert_ms = elapsed(t);
    t = now_ms();
    if (number(db, "SELECT count(*) FROM messages WHERE subject LIKE '%numer 77%'") != 11 ||
        number(db, "SELECT uid FROM messages WHERE folder_id = 1 ORDER BY date_ts DESC LIMIT 1") != MESSAGES) {
        fail(r, db, "odczyt"); goto done;
    }
    r->search_ms = elapsed(t);

    /* As if the power went out in the middle of a transaction: a tiny cache makes SQLite write
     * changed pages early, then the unfinished database and its journal are copied. */
    if (sqlite3_exec(db, "PRAGMA cache_size=5; BEGIN; UPDATE messages SET subject = 'zepsute', unread = 0;",
                     NULL, NULL, NULL) != SQLITE_OK) { fail(r, db, "UPDATE"); goto done; }
    if (!copy(name[0], name[2]) || !copy(name[1], name[3])) { fail(r, NULL, "kopia dziennika"); goto done; }
    sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    if (!intact(db) || number(db, "SELECT count(*) FROM messages WHERE unread = 1") != MESSAGES) {
        fail(r, db, "wycofanie zmian"); goto done;
    }
    sqlite3_close(db);
    db = NULL;
    if (sqlite3_open(name[2], &db) != SQLITE_OK || !intact(db) ||
        number(db, "SELECT count(*) FROM messages WHERE unread = 1 AND subject LIKE 'Wiadomo%'") != MESSAGES) {
        fail(r, db, "odzyskanie po przerwaniu"); goto done;
    }
    ok = 1;
done:
    sqlite3_close(db);
    for (i = 0; i < 4; i++)
        DeleteFile((STRPTR)name[i]);
    return ok;
}
