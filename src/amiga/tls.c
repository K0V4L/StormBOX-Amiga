/* Compiled with -DTLS_API=5 or 6 and the include path of that AmiSSL SDK, see Makefile. */
#if TLS_API == 5
#define AmiSSLMasterBase AmiSSLMasterBase5
#define AmiSSLBase AmiSSLBase5
#define AmiSSLExtBase AmiSSLExtBase5
#define TLS_EXPORT tls_v5
#else
#define AmiSSLMasterBase AmiSSLMasterBase6
#define AmiSSLBase AmiSSLBase6
#define AmiSSLExtBase AmiSSLExtBase6
#define TLS_EXPORT tls_v6
#endif
#include "tls.h"
#include "../core/charset.h"
#include <amissl/amissl.h>
#include <amissl/tags.h>
#include <exec/memory.h>
#include <libraries/amissl.h>
#include <libraries/amisslmaster.h>
#include <proto/amissl.h>
#include <proto/amisslmaster.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#if TLS_API == 5
#define API_VERSION AMISSL_V3xx
#else
#define API_VERSION AMISSL_V4xx
#endif

struct Library *AmiSSLMasterBase, *AmiSSLBase, *AmiSSLExtBase;
static SSL_CTX *ctx;
static SSL *ssl;

static void u8(const char *utf8, char *out, size_t cap) { utf8_to_latin2(utf8, strlen(utf8), out, cap); }

static int t_prepare(struct Library *socket_base, LONG *error, const char *ca_file, NetMsg *end)
{
    struct { struct DateStamp ds; ULONG memory; APTR task; } extra;

    if ((AmiSSLMasterBase = OpenLibrary((STRPTR)"amisslmaster.library", AMISSLMASTER_MIN_VERSION)) == NULL)
        return 0;
    if (OpenAmiSSLTags(API_VERSION, AmiSSL_UsesOpenSSLStructs, FALSE,
                       AmiSSL_GetAmiSSLBase, (ULONG)&AmiSSLBase,
                       AmiSSL_GetAmiSSLExtBase, (ULONG)&AmiSSLExtBase,
                       AmiSSL_SocketBase, (ULONG)socket_base,
                       AmiSSL_ErrNoPtr, (ULONG)error, TAG_DONE) != 0) {
        AmiSSLBase = NULL;
        return 0;
    }
    snprintf(end->library, sizeof end->library, "%s", OpenSSL_version(OPENSSL_VERSION));
    /* AmiSSL collects its own randomness; this only adds to it. */
    memset(&extra, 0, sizeof extra);
    DateStamp(&extra.ds);
    extra.memory = AvailMem(MEMF_ANY);
    extra.task = FindTask(NULL);
    RAND_seed(&extra, sizeof extra);
    if ((ctx = SSL_CTX_new(TLS_client_method())) != NULL) {
        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
        SSL_CTX_set_default_verify_paths(ctx);
        if (*ca_file)
            SSL_CTX_load_verify_locations(ctx, ca_file, NULL);
    }
    return 1;
}

static void explain(const LONG *error, NetMsg *end)
{
    long why = SSL_get_verify_result(ssl);
    unsigned long code = ERR_get_error();
    char text[300], reason[160] = "przerwane";

    if (why != X509_V_OK) {
        snprintf(text, sizeof text, "Certyfikat serwera odrzucony: %s", X509_verify_cert_error_string(why));
        if (why == X509_V_ERR_CERT_NOT_YET_VALID || why == X509_V_ERR_CERT_HAS_EXPIRED)
            u8("Najczęstsza przyczyna to zła data w Amidze. Ustaw zegar.", end->hint, sizeof end->hint);
        else if (why == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY || why == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT)
            u8("Brak certyfikatu urzędu w AmiSSL:Certs. Zainstaluj AmiSSL ponownie.", end->hint, sizeof end->hint);
    } else {
        if (code)
            ERR_error_string_n(code, reason, sizeof reason);
        snprintf(text, sizeof text, "Szyfrowanie nie powiodło się: %s (błąd %ld)", reason, (long)*error);
    }
    u8(text, end->text, sizeof end->text);
}

static int t_start(int fd, const char *host, const LONG *error, NetMsg *end)
{
    if (!ctx || (ssl = SSL_new(ctx)) == NULL) {
        u8("AmiSSL: brak pamięci", end->text, sizeof end->text);
        return 0;
    }
    ERR_clear_error();
    /* The certificate must be valid and belong to this server. */
    if (!SSL_set_fd(ssl, fd) || !SSL_set_tlsext_host_name(ssl, host) ||
        !X509_VERIFY_PARAM_set1_host(SSL_get0_param(ssl), host, 0) || SSL_connect(ssl) != 1) {
        explain(error, end);
        return 0;
    }
    snprintf(end->tls, sizeof end->tls, "%s, %s", SSL_get_version(ssl), SSL_get_cipher(ssl));
    return 1;
}

static int t_read(void *unused, char *buf, int len) { (void)unused; return SSL_read(ssl, buf, len); }
static int t_write(void *unused, const char *buf, int len) { (void)unused; return SSL_write(ssl, buf, len); }

static void t_stop(void)
{
    if (ssl) {
        if (SSL_is_init_finished(ssl))
            SSL_shutdown(ssl);
        SSL_free(ssl);
        ssl = NULL;
    }
}

static void t_release(void)
{
    if (ctx)
        SSL_CTX_free(ctx);
    ctx = NULL;
    if (AmiSSLBase)
        CloseAmiSSL();
    if (AmiSSLMasterBase)
        CloseLibrary(AmiSSLMasterBase);
    AmiSSLBase = AmiSSLExtBase = AmiSSLMasterBase = NULL;
}

const Tls TLS_EXPORT = {t_prepare, t_start, t_read, t_write, t_stop, t_release};
