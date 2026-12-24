#include "imap.h"
#include "charset.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    const ImapIo *io;
    char buf[2048];
    int pos, end;
    int failed;
    char line[1024]; /* longer lines are cut, the rest is read and dropped */
    char header[4096];
    unsigned header_len;
} Conn;

static int next(Conn *c)
{
    if (c->pos == c->end) {
        c->pos = 0;
        c->end = c->failed ? 0 : c->io->read(c->io->ctx, c->buf, sizeof c->buf);
        if (c->end <= 0) {
            c->end = 0;
            c->failed = 1;
            return -1;
        }
    }
    return (unsigned char)c->buf[c->pos++];
}

static int read_line(Conn *c)
{
    unsigned n = 0;
    int ch;

    while ((ch = next(c)) >= 0 && ch != '\n')
        if (ch != '\r' && ch && n + 1 < sizeof c->line)
            c->line[n++] = (char)ch;
    c->line[n] = 0;
    return ch >= 0;
}

static int starts(const char *s, const char *upper)
{
    for (; *upper; s++, upper++)
        if ((*s >= 'a' && *s <= 'z' ? *s - 32 : *s) != *upper)
            return 0;
    return 1;
}

static const char *find(const char *s, const char *upper)
{
    for (; *s; s++)
        if (starts(s, upper))
            return s;
    return NULL;
}

static int number(const char *s, unsigned long *out)
{
    unsigned long n = 0;
    int digits = 0;

    for (; *s >= '0' && *s <= '9'; s++, digits++) {
        if (n > (0xFFFFFFFFUL - (unsigned)(*s - '0')) / 10)
            return 0;
        n = n * 10 + (unsigned)(*s - '0');
    }
    *out = n;
    return digits;
}

static int send_all(Conn *c, const char *s)
{
    int left = (int)strlen(s);

    while (left > 0) {
        int n = c->io->write(c->io->ctx, s, left);
        if (n <= 0) {
            c->failed = 1;
            return 0;
        }
        s += n;
        left -= n;
    }
    return 1;
}

static void keep_reply(ImapResult *r, const char *line)
{
    utf8_to_latin2(line, strlen(line), r->reply, sizeof r->reply);
}

/* Sends `tag command` and reads until its tagged reply. */
static int command(Conn *c, const char *tag, const char *text, ImapResult *r)
{
    size_t taglen = strlen(tag);

    if (!send_all(c, tag) || !send_all(c, " ") || !send_all(c, text) || !send_all(c, "\r\n"))
        return IMAP_CONNECTION;
    for (;;) {
        unsigned long n;
        const char *brace, *p;

        if (!read_line(c))
            return IMAP_CONNECTION;
        if (!strncmp(c->line, tag, taglen) && c->line[taglen] == ' ') {
            const char *status = c->line + taglen + 1;
            if (starts(status, "OK"))
                return IMAP_OK;
            keep_reply(r, status);
            return IMAP_PROTOCOL;
        }
        if (starts(c->line, "* BYE"))
            keep_reply(r, c->line + 2);
        if (!strncmp(c->line, "* ", 2)) {
            int digits = number(c->line + 2, &n);
            if (digits && starts(c->line + 2 + digits, " EXISTS"))
                r->messages = n;
        }
        if ((p = find(c->line, "[UIDVALIDITY ")) != NULL)
            number(p + 13, &r->uidvalidity);
        brace = strrchr(c->line, '{');
        if (brace && c->line[0] == '*' && number(brace + 1, &n) && brace[1 + strspn(brace + 1, "0123456789")] == '}') {
            /* A literal: exactly n bytes follow, whatever they contain. */
            while (n--) {
                int ch = next(c);
                if (ch < 0)
                    return IMAP_CONNECTION;
                if (ch && c->header_len + 1 < sizeof c->header)
                    c->header[c->header_len++] = (char)ch;
            }
            c->header[c->header_len] = 0;
        }
    }
}

/* An IMAP quoted string. Refuses what it cannot carry. */
static int quoted(char *out, unsigned cap, const char *s)
{
    unsigned n = 0;

    out[n++] = '"';
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch < 32 || ch > 126 || n + 4 > cap)
            return 0;
        if (ch == '"' || ch == '\\')
            out[n++] = '\\';
        out[n++] = (char)ch;
    }
    out[n++] = '"';
    out[n] = 0;
    return 1;
}

/* Unfolds and decodes one header field of c->header. */
static void header_field(Conn *c, const char *upper_name, char *out, unsigned cap)
{
    const char *p = c->header;
    char value[1024];
    unsigned n = 0;

    out[0] = 0;
    while (*p) {
        if (starts(p, upper_name)) {
            p += strlen(upper_name);
            while (*p == ' ' || *p == '\t')
                p++;
            while (*p) {
                if (*p == '\n' && p[1] != ' ' && p[1] != '\t')
                    break;
                if (*p != '\r' && *p != '\n' && n + 1 < sizeof value)
                    value[n++] = *p;
                p++;
            }
            value[n] = 0;
            header_to_latin2(value, out, cap);
            return;
        }
        while (*p && *p++ != '\n')
            ;
    }
}

static void step(const ImapIo *io, const char *utf8)
{
    char text[120];

    if (io->step) {
        utf8_to_latin2(utf8, strlen(utf8), text, sizeof text);
        io->step(io->ctx, text);
    }
}

int imap_probe(const ImapIo *io, const char *user, const char *password, ImapResult *r)
{
    static Conn c; /* one probe at a time; too big for a small stack */
    char u[260], p[260], cmd[540];
    unsigned long total;
    int rc;

    memset(r, 0, sizeof *r);
    memset(&c, 0, sizeof c);
    c.io = io;
    if (!*user || !*password || !quoted(u, sizeof u, user) || !quoted(p, sizeof p, password))
        return IMAP_BAD_INPUT;
    if (!read_line(&c))
        return IMAP_CONNECTION;
    if (!starts(c.line, "* OK")) {
        keep_reply(r, c.line);
        return IMAP_PROTOCOL;
    }
    step(io, "Serwer się zgłosił");

    snprintf(cmd, sizeof cmd, "LOGIN %s %s", u, p);
    rc = command(&c, "A1", cmd, r);
    memset(cmd, 0, sizeof cmd);
    memset(p, 0, sizeof p);
    if (rc != IMAP_OK)
        return rc == IMAP_PROTOCOL ? IMAP_LOGIN : rc;
    step(io, "Zalogowano");

    r->messages = 0;
    if ((rc = command(&c, "A2", "EXAMINE INBOX", r)) != IMAP_OK)
        return rc;
    total = r->messages;
    step(io, "Otwarto Odebrane (tylko do odczytu)");

    if (total) {
        c.header_len = 0;
        snprintf(cmd, sizeof cmd, "FETCH %lu (BODY.PEEK[HEADER.FIELDS (FROM SUBJECT)])", total);
        if ((rc = command(&c, "A3", cmd, r)) != IMAP_OK)
            return rc;
        header_field(&c, "FROM:", r->from, sizeof r->from);
        header_field(&c, "SUBJECT:", r->subject, sizeof r->subject);
    }
    r->messages = total;
    command(&c, "A4", "LOGOUT", r);
    r->messages = total;
    r->reply[0] = 0;
    return IMAP_OK;
}

void normalize_password(const char *in, char *out, unsigned cap)
{
    unsigned letters = 0, n = 0, other = 0;
    const char *p;

    if (!cap)
        return;
    for (p = in; *p; p++) {
        if (*p >= 'a' && *p <= 'z')
            letters++;
        else if (*p != ' ')
            other++;
    }
    for (p = in; *p && n + 1 < cap; p++)
        if (*p != ' ' || other || letters != 16)
            out[n++] = *p;
    out[n] = 0;
}
