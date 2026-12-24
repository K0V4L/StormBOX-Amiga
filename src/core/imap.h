/* The read-only IMAP exchange of the test program. Portable C: the caller supplies the
 * connection, so the same code runs against a scripted server in tests/. */
#ifndef IMAP_H
#define IMAP_H

typedef struct {
    /* Both return the number of bytes handled, 0 at end of stream, <0 on error. */
    int (*read)(void *ctx, char *buf, int len);
    int (*write)(void *ctx, const char *buf, int len);
    /* Called with a short Polish text (ISO 8859-2) when a step is finished. May be NULL. */
    void (*step)(void *ctx, const char *text);
    void *ctx;
} ImapIo;

enum { IMAP_OK, IMAP_CONNECTION, IMAP_LOGIN, IMAP_PROTOCOL, IMAP_BAD_INPUT };

typedef struct {
    unsigned long messages, uidvalidity;
    char from[160], subject[200]; /* newest message, ISO 8859-2 */
    char reply[200];              /* what the server said when a step failed */
} ImapResult;

/* Logs in, opens INBOX with EXAMINE and reads the newest message's headers with BODY.PEEK, so
 * nothing changes on the server. */
int imap_probe(const ImapIo *io, const char *user, const char *password, ImapResult *res);

/* Google shows app passwords as four groups of four letters; removes the spaces from those and
 * leaves any other password alone. */
void normalize_password(const char *in, char *out, unsigned cap);
#endif
