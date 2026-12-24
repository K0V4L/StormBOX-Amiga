/* Host tests of the portable core: make check */
#include "../src/core/charset.h"
#include "../src/core/imap.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static const char *l2(const char *utf8)
{
    static char out[256];
    utf8_to_latin2(utf8, strlen(utf8), out, sizeof out);
    return out;
}

static const char *hdr(const char *in)
{
    static char out[256];
    header_to_latin2(in, out, sizeof out);
    return out;
}

static void charset_tests(void)
{
    char small[4], ascii[64];

    CHECK(!strcmp(l2("Zażółć gęślą jaźń"), "Za\xBF\xF3\xB3\xE6 g\xEA\xB6l\xB1 ja\xBC\xF1"));
    CHECK(!strcmp(l2("ZAŻÓŁĆ GĘŚLĄ JAŹŃ"), "ZA\xAF\xD3\xA3\xC6 G\xCA\xA6L\xA1 JA\xAC\xD1"));
    CHECK(!strcmp(l2("„tak” – 5 € …"), "\"tak\" - 5 EUR ..."));
    CHECK(!strcmp(l2("z\xCC\x87o\xCC\x81"), "\xBF\xF3")); /* decomposed, as macOS sends it */
    CHECK(!strcmp(l2("Señor \xF0\x9F\x98\x80"), "Senor ?"));
    CHECK(!strcmp(l2("a\xC5"), "a?"));         /* cut sequence */
    CHECK(!strcmp(l2("\xC0\xAF\x1B["), "???[")); /* overlong form, escape code */
    utf8_to_latin2("abcdef", 6, small, sizeof small);
    CHECK(!strcmp(small, "abc"));
    CHECK(!strcmp(hdr("=?UTF-8?Q?Za=C5=BC=C3=B3=C5=82=C4=87_tak?="), "Za\xBF\xF3\xB3\xE6 tak"));
    CHECK(!strcmp(hdr("Re: =?utf-8?B?xbzDs8WCdw==?= ok"), "Re: \xBF\xF3\xB3w ok"));
    CHECK(!strcmp(hdr("=?utf-8?Q?=C5?= =?UTF-8?Q?=BC?="), "\xBF")); /* letter split in two words */
    CHECK(!strcmp(hdr("=?windows-1250?Q?=9C=B9?= =?iso-8859-2?Q?=B6=B1?="), "\xB6\xB1\xB6\xB1"));
    CHECK(!strcmp(hdr("=?utf-8?Q?broken"), "=?utf-8?Q?broken"));
    CHECK(!strcmp(hdr("a =? b"), "a =? b"));
    latin2_to_ascii(l2("Zażółć ŁÓDŹ"), ascii, sizeof ascii);
    CHECK(!strcmp(ascii, "Zazolc LODZ"));
}

typedef struct {
    const char *in;
    char out[2048];
    int chunk, outlen, steps;
} Script;

static int rd(void *ctx, char *buf, int len)
{
    Script *s = ctx;
    int n = (int)strlen(s->in);
    if (n > len) n = len;
    if (n > s->chunk) n = s->chunk;
    memcpy(buf, s->in, (size_t)n);
    s->in += n;
    return n;
}

static int wr(void *ctx, const char *buf, int len)
{
    Script *s = ctx;
    int n = len > s->chunk ? s->chunk : len;
    memcpy(s->out + s->outlen, buf, (size_t)n);
    s->out[s->outlen += n] = 0;
    return n;
}

static void st(void *ctx, const char *t) { (void)t; ((Script *)ctx)->steps++; }

static int probe(Script *s, const char *server, int chunk, const char *user, const char *pass, ImapResult *r)
{
    ImapIo io;
    memset(s, 0, sizeof *s);
    s->in = server;
    s->chunk = chunk;
    io.read = rd; io.write = wr; io.step = st; io.ctx = s;
    return imap_probe(&io, user, pass, r);
}

#define LOGGED_IN "* OK Gimap ready\r\n* CAPABILITY IMAP4rev1\r\nA1 OK done\r\n"

static void imap_tests(void)
{
    static const char good[] = LOGGED_IN
        "* FLAGS (\\Seen)\r\n* OK [UIDVALIDITY 1234567890] ok\r\n* 0 RECENT\r\n* 42 EXISTS\r\n* 3 RECENT\r\nA2 OK [READ-ONLY] ok\r\n"
        "* 42 FETCH (BODY[HEADER.FIELDS (FROM SUBJECT)] {93}\r\n"
        "From: Ola <ola@wp.pl>\r\nSubject: =?UTF-8?Q?Za=C5=BC?=\r\n =?UTF-8?Q?=C3=B3=C5=82?=\r\nA3 NO fake\r\n\r\n)\r\n"
        "A3 OK ok\r\n* BYE bye\r\nA4 OK bye\r\n";
    static const int chunks[] = {1, 7, 4096};
    Script s;
    ImapResult r;
    char pw[64];
    unsigned i;

    for (i = 0; i < 3; i++) {
        CHECK(probe(&s, good, chunks[i], "a@gmail.com", "x\"y\\z", &r) == IMAP_OK);
        CHECK(r.messages == 42 && r.uidvalidity == 1234567890UL);
        CHECK(!strcmp(r.from, "Ola <ola@wp.pl>"));
        CHECK(!strcmp(r.subject, "Za\xBF\xF3\xB3"));
        CHECK(!strcmp(s.out, "A1 LOGIN \"a@gmail.com\" \"x\\\"y\\\\z\"\r\nA2 EXAMINE INBOX\r\n"
                             "A3 FETCH 42 (BODY.PEEK[HEADER.FIELDS (FROM SUBJECT)])\r\nA4 LOGOUT\r\n"));
        CHECK(s.steps == 3);
    }
    CHECK(probe(&s, "* OK hi\r\nA1 NO [ALERT] Application-specific password required\r\n", 99, "a", "b", &r) == IMAP_LOGIN);
    CHECK(strstr(r.reply, "Application-specific") != NULL);
    CHECK(probe(&s, "* BYE busy\r\n", 99, "a", "b", &r) == IMAP_PROTOCOL && strstr(r.reply, "busy"));
    CHECK(probe(&s, "* OK hi\r\n* BYE gone\r\n", 99, "a", "b", &r) == IMAP_CONNECTION);
    CHECK(probe(&s, LOGGED_IN "* 1 EXISTS\r\nA2 OK\r\n* 1 FETCH (BODY[] {500}\r\nshort", 99, "a", "b", &r) == IMAP_CONNECTION);
    CHECK(probe(&s, LOGGED_IN "* 0 EXISTS\r\nA2 OK\r\nA4 OK\r\n", 99, "a", "b", &r) == IMAP_OK && r.messages == 0);
    CHECK(!strstr(s.out, "FETCH"));
    CHECK(probe(&s, "* OK hi\r\n", 99, "a", "b\r\nA9 DELETE INBOX", &r) == IMAP_BAD_INPUT && !s.outlen);
    normalize_password("abcd efgh ijkl mnop", pw, sizeof pw);
    CHECK(!strcmp(pw, "abcdefghijklmnop"));
    normalize_password("moje haslo 1", pw, sizeof pw);
    CHECK(!strcmp(pw, "moje haslo 1"));
}

int main(void)
{
    charset_tests();
    imap_tests();
    printf(failures ? "%d checks failed\n" : "core: all checks passed\n", failures);
    return failures != 0;
}
