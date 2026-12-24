#include "net.h"
#include "../core/charset.h"
#include "tls.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <netdb.h>
#include <netinet/in.h>
#include <proto/bsdsocket.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>

/* Used by the network process only. */
struct Library *SocketBase;

static const Tls *const tls_versions[] = {&tls_v6, &tls_v5};

static struct {
    struct MsgPort *reply;
    struct Process *process;
    int running;
    char host[200], user[200], password[200], ca_file[200];
    int port;
    LONG error; /* errno of this process */
} job;

static const char *u8(const char *utf8, char *buf, size_t cap)
{
    utf8_to_latin2(utf8, strlen(utf8), buf, cap);
    return buf;
}

static NetMsg *message(int kind)
{
    NetMsg *m = AllocVec(sizeof *m, MEMF_PUBLIC | MEMF_CLEAR);

    if (m) {
        m->msg.mn_Length = sizeof *m;
        m->kind = kind;
    }
    return m;
}

static void step(void *ctx, const char *latin2)
{
    NetMsg *m = message(NET_STEP);

    (void)ctx;
    if (m) {
        strncpy(m->text, latin2, sizeof m->text - 1);
        PutMsg(job.reply, &m->msg);
    }
}

static void step8(const char *utf8)
{
    char buf[200];
    step(NULL, u8(utf8, buf, sizeof buf));
}

static int stopped(void) { return (SetSignal(0, 0) & SIGBREAKF_CTRL_C) != 0; }

static int open_socket(NetMsg *end)
{
    struct sockaddr_in addr;
    struct hostent *he;
    struct timeval limit;
    LONG why;
    int fd;
    char text[300];

    he = gethostbyname((STRPTR)job.host);
    if (!he || !he->h_addr_list[0] || he->h_length != 4) {
        u8("Nie znam adresu tego serwera", end->text, sizeof end->text);
        u8("Sprawdź, czy sieć działa i czy nazwa serwera jest poprawna.", end->hint, sizeof end->hint);
        return -1;
    }
    memset(&addr, 0, sizeof addr);
    addr.sin_len = sizeof addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)job.port);
    memcpy(&addr.sin_addr, he->h_addr_list[0], 4);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0) {
        /* A silent server must not hold the test forever. Stacks without these options ignore them. */
        limit.tv_sec = 45;
        limit.tv_usec = 0;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (APTR)&limit, sizeof limit);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (APTR)&limit, sizeof limit);
        if (connect(fd, (struct sockaddr *)&addr, sizeof addr) == 0)
            return fd;
        why = job.error; /* CloseSocket() may change it */
        CloseSocket(fd);
    } else
        why = job.error;
    snprintf(text, sizeof text, "Brak połączenia z %s:%d (błąd %ld)", job.host, job.port, (long)why);
    u8(text, end->text, sizeof end->text);
    return -1;
}

static void imap_failure(int rc, const ImapResult *r, NetMsg *end)
{
    char text[60];

    switch (rc) {
    case IMAP_BAD_INPUT:
        u8("Wpisz adres i hasło (bez polskich liter)", end->text, sizeof end->text);
        return;
    case IMAP_CONNECTION:
        u8("Serwer przerwał połączenie", end->text, sizeof end->text);
        return;
    case IMAP_LOGIN:
        snprintf(end->text, sizeof end->text, "%s %s", u8("Logowanie odrzucone:", text, sizeof text), r->reply);
        u8("Gmail wymaga hasła aplikacji: myaccount.google.com/apppasswords", end->hint, sizeof end->hint);
        return;
    }
    snprintf(end->text, sizeof end->text, "%s %s", u8("Błąd serwera:", text, sizeof text), r->reply);
}

static void talk(const Tls *tls, NetMsg *end)
{
    ImapIo io;
    int fd, rc;
    char text[260];

    snprintf(text, sizeof text, "Łączenie z %s:%d", job.host, job.port);
    step8(text);
    if ((fd = open_socket(end)) < 0)
        return;
    if (tls->start(fd, job.host, &job.error, end)) {
        snprintf(text, sizeof text, "Szyfrowanie: %s", end->tls);
        step8(text);
        io.read = tls->read;
        io.write = tls->write;
        io.step = step;
        io.ctx = NULL;
        rc = imap_probe(&io, job.user, job.password, &end->mail);
        if (rc == IMAP_OK) {
            end->kind = NET_OK;
            u8("Połączenie i logowanie działają", end->text, sizeof end->text);
        } else
            imap_failure(rc, &end->mail, end);
    }
    tls->stop();
    CloseSocket(fd);
}

static void run(NetMsg *end)
{
    unsigned i;

    if ((SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 4)) == NULL) {
        u8("Sieć nie działa: brak bsdsocket.library", end->text, sizeof end->text);
        u8("Uruchom najpierw połączenie z internetem (Roadshow lub inny stos TCP/IP).", end->hint, sizeof end->hint);
        return;
    }
    SocketBaseTags(SBTM_SETVAL(SBTC_ERRNOPTR(sizeof job.error)), (ULONG)&job.error,
                   SBTM_SETVAL(SBTC_BREAKMASK), SIGBREAKF_CTRL_C, TAG_DONE);
    /* AmiSSL 5 and 6 are not binary compatible and either may be the only one installed. */
    for (i = 0; i < sizeof tls_versions / sizeof tls_versions[0]; i++) {
        if (tls_versions[i]->prepare(SocketBase, &job.error, job.ca_file, end)) {
            talk(tls_versions[i], end);
            tls_versions[i]->release();
            return;
        }
        tls_versions[i]->release();
    }
    u8("Brak AmiSSL w wersji 5 lub 6", end->text, sizeof end->text);
    u8("Zainstaluj AmiSSL ze strony github.com/jens-maus/amissl", end->hint, sizeof end->hint);
}

static void process(void)
{
    NetMsg *end;

    Forbid();
    job.process = (struct Process *)FindTask(NULL);
    Permit();
    end = message(NET_FAILED);
    if (end)
        run(end);
    if (SocketBase) CloseLibrary(SocketBase);
    SocketBase = NULL;
    memset(job.password, 0, sizeof job.password);
    if (end && end->kind == NET_FAILED && stopped()) {
        u8("Przerwano", end->text, sizeof end->text);
        end->hint[0] = 0;
    }
    /* Forbid() lasts until this process is gone, so the program cannot be unloaded before that. */
    Forbid();
    job.running = 0;
    job.process = NULL;
    if (end)
        PutMsg(job.reply, &end->msg);
    else
        Signal(job.reply->mp_SigTask, 1UL << job.reply->mp_SigBit);
}

int net_start(struct MsgPort *reply, const char *server, const char *user, const char *password, const char *ca_file)
{
    const char *colon = strrchr(server, ':');
    size_t n = colon ? (size_t)(colon - server) : strlen(server);
    struct Process *started;

    if (job.running || !n || n >= sizeof job.host || strlen(user) >= sizeof job.user || strlen(password) >= sizeof job.password)
        return 0;
    memset(&job, 0, sizeof job);
    memcpy(job.host, server, n);
    job.port = colon ? atoi(colon + 1) : 993;
    strcpy(job.user, user);
    normalize_password(password, job.password, sizeof job.password);
    if (ca_file)
        strncpy(job.ca_file, ca_file, sizeof job.ca_file - 1);
    job.reply = reply;
    job.running = 1;
    /* The process may be finished before this call returns, so it registers itself in `job`. */
    started = CreateNewProcTags(NP_Entry, (ULONG)process, NP_Name, (ULONG)"StormBOX siec",
                                NP_StackSize, 131072, NP_Priority, -1, TAG_DONE);
    if (!started)
        job.running = 0;
    return started != NULL;
}

void net_abort(void)
{
    Forbid();
    if (job.process)
        Signal(&job.process->pr_Task, SIGBREAKF_CTRL_C);
    Permit();
}

int net_running(void) { return job.running; }
void net_free(NetMsg *m) { FreeVec(m); }
