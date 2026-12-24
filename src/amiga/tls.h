/* TLS through AmiSSL. tls.c is compiled twice, once with the SDK of AmiSSL 5 (OpenSSL 3) and
 * once with that of AmiSSL 6 (OpenSSL 4). One connection at a time, in one process. */
#ifndef TLS_H
#define TLS_H
#include "net.h"
#include <exec/libraries.h>

typedef struct {
    /* 0 when this AmiSSL version is not installed. Fills in end->library. */
    int (*prepare)(struct Library *socket_base, LONG *error, const char *ca_file, NetMsg *end);
    /* Handshake with a full certificate check. Fills in end->tls, or end->text and end->hint. */
    int (*start)(int fd, const char *host, const LONG *error, NetMsg *end);
    int (*read)(void *unused, char *buf, int len);
    int (*write)(void *unused, const char *buf, int len);
    void (*stop)(void);
    void (*release)(void);
} Tls;

extern const Tls tls_v5, tls_v6;
#endif
