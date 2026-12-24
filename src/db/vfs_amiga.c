/* SQLite storage layer on dos.library. SQLite is built with SQLITE_OS_OTHER=1 and without WAL.
 *
 * One process uses the database, so there is no locking between programs. Files are limited to
 * 2 GB, which is why the plan keeps message bodies outside the database. */
#include "sqlite3.h"
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

typedef struct {
    sqlite3_file base;
    BPTR fh;
    char *delete_name; /* set for SQLITE_OPEN_DELETEONCLOSE */
} AmigaFile;

#define MAX_PATH 512
#define LIMIT 0x7FFFFFFFL

static int f_close(sqlite3_file *f)
{
    AmigaFile *a = (AmigaFile *)f;

    if (a->fh)
        Close(a->fh);
    a->fh = 0;
    if (a->delete_name) {
        DeleteFile((STRPTR)a->delete_name);
        sqlite3_free(a->delete_name);
        a->delete_name = NULL;
    }
    return SQLITE_OK;
}

/* Seek() returns the old position, so a second call is needed to learn the size. Some file
 * systems return 0 instead of -1 on failure; IoErr() tells them apart. */
static LONG file_size(BPTR fh)
{
    LONG size;

    SetIoErr(0);
    if (Seek(fh, 0, OFFSET_END) == -1)
        return -1;
    size = Seek(fh, 0, OFFSET_CURRENT);
    return size == 0 && IoErr() ? -1 : size;
}

static int f_read(sqlite3_file *f, void *buf, int n, sqlite3_int64 at)
{
    AmigaFile *a = (AmigaFile *)f;
    LONG size = file_size(a->fh), got = 0;

    if (size < 0)
        return SQLITE_IOERR_READ;
    if (at < size) {
        if (Seek(a->fh, (LONG)at, OFFSET_BEGINNING) == -1)
            return SQLITE_IOERR_READ;
        got = Read(a->fh, buf, n);
        if (got < 0)
            return SQLITE_IOERR_READ;
    }
    if (got == n)
        return SQLITE_OK;
    memset((char *)buf + got, 0, (size_t)(n - got));
    return SQLITE_IOERR_SHORT_READ;
}

static int write_all(BPTR fh, const void *buf, LONG n)
{
    if (Write(fh, (APTR)buf, n) == n)
        return SQLITE_OK;
    return IoErr() == ERROR_DISK_FULL ? SQLITE_FULL : SQLITE_IOERR_WRITE;
}

static int f_write(sqlite3_file *f, const void *buf, int n, sqlite3_int64 at)
{
    static const char zeros[512];
    AmigaFile *a = (AmigaFile *)f;
    LONG size = file_size(a->fh);
    int rc;

    if (size < 0)
        return SQLITE_IOERR_WRITE;
    if (at + n > LIMIT)
        return SQLITE_FULL;
    /* Seeking past the end fails on AmigaOS, so the gap is written. */
    while (size < at) {
        LONG gap = (LONG)at - size;
        if (gap > (LONG)sizeof zeros)
            gap = sizeof zeros;
        if ((rc = write_all(a->fh, zeros, gap)) != SQLITE_OK)
            return rc;
        size += gap;
    }
    if (Seek(a->fh, (LONG)at, OFFSET_BEGINNING) == -1)
        return SQLITE_IOERR_WRITE;
    return write_all(a->fh, buf, n);
}

static int f_truncate(sqlite3_file *f, sqlite3_int64 size)
{
    AmigaFile *a = (AmigaFile *)f;

    if (size > LIMIT)
        return SQLITE_IOERR_TRUNCATE;
    return SetFileSize(a->fh, (LONG)size, OFFSET_BEGINNING) == -1 ? SQLITE_IOERR_TRUNCATE : SQLITE_OK;
}

/* Asks the file system to write its buffers to disk. File systems that do not know the packet
 * do not buffer writes, so its result is not an error. */
static void flush_port(struct MsgPort *port)
{
    if (port)
        DoPkt(port, ACTION_FLUSH, 0, 0, 0, 0, 0);
}

static int f_sync(sqlite3_file *f, int flags)
{
    (void)flags;
    flush_port(((struct FileHandle *)BADDR(((AmigaFile *)f)->fh))->fh_Type);
    return SQLITE_OK;
}

static int f_size(sqlite3_file *f, sqlite3_int64 *size)
{
    LONG n = file_size(((AmigaFile *)f)->fh);

    *size = n < 0 ? 0 : n;
    return n < 0 ? SQLITE_IOERR_FSTAT : SQLITE_OK;
}

static int f_lock(sqlite3_file *f, int level) { (void)f; (void)level; return SQLITE_OK; }
static int f_reserved(sqlite3_file *f, int *out) { (void)f; *out = 0; return SQLITE_OK; }
static int f_control(sqlite3_file *f, int op, void *arg) { (void)f; (void)op; (void)arg; return SQLITE_NOTFOUND; }
static int f_sector(sqlite3_file *f) { (void)f; return 512; }
static int f_traits(sqlite3_file *f) { (void)f; return 0; }

static const sqlite3_io_methods methods = {
    1, f_close, f_read, f_write, f_truncate, f_sync, f_size,
    f_lock, f_lock, f_reserved, f_control, f_sector, f_traits,
    0, 0, 0, 0, 0, 0
};

static int v_open(sqlite3_vfs *v, const char *name, sqlite3_file *f, int flags, int *out_flags)
{
    static unsigned serial;
    AmigaFile *a = (AmigaFile *)f;
    char temp[40];
    BPTR lock;

    (void)v;
    memset(a, 0, sizeof *a);
    if (!name) {
        sqlite3_snprintf(sizeof temp, temp, "T:storm-%08x-%u", (unsigned)FindTask(NULL), ++serial);
        name = temp;
    }
    if (flags & SQLITE_OPEN_EXCLUSIVE) {
        lock = Lock((STRPTR)name, SHARED_LOCK);
        if (lock) {
            UnLock(lock);
            return SQLITE_CANTOPEN;
        }
    }
    a->fh = Open((STRPTR)name, MODE_OLDFILE);
    if (!a->fh && (flags & SQLITE_OPEN_CREATE)) {
        /* MODE_NEWFILE keeps an exclusive lock, so the new file is reopened. */
        BPTR created = Open((STRPTR)name, MODE_NEWFILE);
        if (created) {
            Close(created);
            a->fh = Open((STRPTR)name, MODE_OLDFILE);
        }
    }
    if (!a->fh)
        return SQLITE_CANTOPEN;
    if (flags & SQLITE_OPEN_DELETEONCLOSE) {
        a->delete_name = sqlite3_mprintf("%s", name);
        if (!a->delete_name) {
            f_close(f);
            return SQLITE_NOMEM;
        }
    }
    if (out_flags)
        *out_flags = flags;
    a->base.pMethods = &methods;
    return SQLITE_OK;
}

static int v_delete(sqlite3_vfs *v, const char *name, int sync_dir)
{
    (void)v;
    if (!DeleteFile((STRPTR)name))
        return IoErr() == ERROR_OBJECT_NOT_FOUND ? SQLITE_IOERR_DELETE_NOENT : SQLITE_IOERR_DELETE;
    if (sync_dir) {
        struct DevProc *dp = GetDeviceProc((STRPTR)name, NULL);
        if (dp) {
            flush_port(dp->dvp_Port);
            FreeDeviceProc(dp);
        }
    }
    return SQLITE_OK;
}

static int v_access(sqlite3_vfs *v, const char *name, int flags, int *out)
{
    BPTR lock = Lock((STRPTR)name, SHARED_LOCK);

    (void)v;
    *out = lock != 0;
    if (lock) {
        if (flags == SQLITE_ACCESS_READWRITE) {
            struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
            if (fib) {
                if (Examine(lock, fib) && (fib->fib_Protection & FIBF_WRITE))
                    *out = 0;
                FreeDosObject(DOS_FIB, fib);
            }
        }
        UnLock(lock);
    }
    return SQLITE_OK;
}

static int v_fullpath(sqlite3_vfs *v, const char *name, int cap, char *out)
{
    (void)v;
    out[0] = 0;
    if (!strchr(name, ':') && !GetCurrentDirName((STRPTR)out, cap))
        return SQLITE_CANTOPEN;
    return AddPart((STRPTR)out, (STRPTR)name, cap) ? SQLITE_OK : SQLITE_CANTOPEN;
}

static int v_random(sqlite3_vfs *v, int n, char *out)
{
    struct DateStamp ds;
    ULONG x;
    int i;

    /* Only for temporary names and journal nonces, never for secrets. */
    (void)v;
    DateStamp(&ds);
    x = (ULONG)ds.ds_Days * 4320000UL + (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick;
    x ^= (ULONG)FindTask(NULL) ^ (AvailMem(MEMF_ANY) << 7);
    for (i = 0; i < n; i++) {
        x = x * 1664525UL + 1013904223UL;
        out[i] = (char)(x >> 24);
    }
    return n;
}

static int v_sleep(sqlite3_vfs *v, int us)
{
    int ticks = (us + 19999) / 20000;

    (void)v;
    Delay(ticks);
    return ticks * 20000;
}

static int v_time64(sqlite3_vfs *v, sqlite3_int64 *ms)
{
    struct DateStamp ds;

    /* Julian day of 1978-01-01, the first day of AmigaOS, is 2443509.5. Local time. */
    (void)v;
    DateStamp(&ds);
    *ms = (sqlite3_int64)24435095 * 8640000 + (sqlite3_int64)ds.ds_Days * 86400000 +
          (sqlite3_int64)ds.ds_Minute * 60000 + (sqlite3_int64)ds.ds_Tick * 20;
    return SQLITE_OK;
}

static int v_time(sqlite3_vfs *v, double *jd)
{
    sqlite3_int64 ms;

    v_time64(v, &ms);
    *jd = (double)ms / 86400000.0;
    return SQLITE_OK;
}

static int v_error(sqlite3_vfs *v, int n, char *buf) { (void)v; (void)n; (void)buf; return (int)IoErr(); }

int sqlite3_os_init(void)
{
    static sqlite3_vfs vfs = {
        2, sizeof(AmigaFile), MAX_PATH, 0, "amiga", 0,
        v_open, v_delete, v_access, v_fullpath, 0, 0, 0, 0,
        v_random, v_sleep, v_time, v_error, v_time64, 0, 0, 0
    };
    return sqlite3_vfs_register(&vfs, 1);
}

int sqlite3_os_end(void) { return SQLITE_OK; }
