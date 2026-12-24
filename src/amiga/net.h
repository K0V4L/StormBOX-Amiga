/* The network process: one connection test at a time, reporting through a message port. */
#ifndef NET_H
#define NET_H
#include "../core/imap.h"
#include <exec/ports.h>

enum { NET_STEP, NET_OK, NET_FAILED };

typedef struct {
    struct Message msg;
    int kind;                 /* anything but NET_STEP is the last message */
    char text[300];           /* ISO 8859-2 */
    char hint[240];           /* what the user can do about a failure */
    char tls[120];            /* protocol and cipher, once connected */
    char library[80];         /* AmiSSL's OpenSSL version */
    ImapResult mail;          /* filled in for NET_OK */
} NetMsg;

/* Starts the process. `server` is host or host:port (993). `ca_file` may be NULL. The strings
 * are copied. Returns 0 when it could not start or a test is still running. */
int net_start(struct MsgPort *reply, const char *server, const char *user, const char *password,
              const char *ca_file);
/* Interrupts a running test; its last message still arrives. */
void net_abort(void);
int net_running(void);
/* Call for the last message after GetMsg(), before starting again. Frees any NetMsg. */
void net_free(NetMsg *m);
#endif
