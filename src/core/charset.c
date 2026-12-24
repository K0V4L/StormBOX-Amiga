#include "charset.h"
#include "../gen/charsets.h"
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    char *p;
    size_t left; /* without the final zero */
} Out;

static void put(Out *o, char c)
{
    if (o->left) {
        *o->p++ = c;
        o->left--;
    }
}

static void puts_(Out *o, const char *s)
{
    while (*s)
        put(o, *s++);
}

static void put_ucs(Out *o, const char *start, unsigned long c)
{
    size_t i;

    if (c < 128) {
        /* Control characters could move text around on the screen. */
        put(o, c == '\t' || c == '\n' || c == '\r' ? ' ' : c < 32 || c == 127 ? '?' : (char)c);
        return;
    }
    if (c >= 0x300 && c < 0x370) {
        if (o->p > start)
            for (i = 0; i < COUNT(composed); i++)
                if (composed[i][0] == (unsigned char)o->p[-1] && composed[i][1] == c) {
                    o->p[-1] = (char)composed[i][2];
                    break;
                }
        return;
    }
    if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F) {
        put(o, ' ');
        return;
    }
    if (c == 0xAD || (c >= 0x200B && c <= 0x200F) || c == 0x2060 || c == 0xFEFF ||
        (c >= 0xFE00 && c <= 0xFE0F))
        return;
    if (c >= 0xA0)
        for (i = 32; i < 128; i++)
            if (latin2_to_ucs[i] == c) {
                put(o, (char)(i + 128));
                return;
            }
    switch (c) {
    case 0x2018: case 0x2019: case 0x201A: case 0x2032: put(o, '\''); return;
    case 0x201C: case 0x201D: case 0x201E: case 0xAB: case 0xBB: put(o, '"'); return;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2212: put(o, '-'); return;
    case 0x2022: case 0xB7: put(o, '*'); return;
    case 0x2026: puts_(o, "..."); return;
    case 0x20AC: puts_(o, "EUR"); return;
    case 0x2122: puts_(o, "(TM)"); return;
    case 0xA9: puts_(o, "(C)"); return;
    case 0xAE: puts_(o, "(R)"); return;
    }
    for (i = 0; i < COUNT(plain_letters); i++)
        if (plain_letters[i][0] == c) {
            put(o, (char)plain_letters[i][1]);
            return;
        }
    put(o, '?');
}

static unsigned long next_utf8(const unsigned char **p, const unsigned char *end)
{
    static const unsigned long least[4] = {0, 0x80, 0x800, 0x10000};
    unsigned long c = *(*p)++;
    int more, i;

    if (c < 0x80)
        return c;
    if (c >= 0xC2 && c < 0xE0) { more = 1; c &= 0x1F; }
    else if (c >= 0xE0 && c < 0xF0) { more = 2; c &= 0x0F; }
    else if (c >= 0xF0 && c < 0xF5) { more = 3; c &= 0x07; }
    else return 0xFFFD;
    for (i = 0; i < more; i++) {
        if (*p >= end || (**p & 0xC0) != 0x80)
            return 0xFFFD;
        c = c << 6 | (*(*p)++ & 0x3F);
    }
    return c < least[more] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000) ? 0xFFFD : c;
}

static int same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a;
        if (x != *b)
            return 0;
    }
    return *a == *b;
}

static void convert(Out *o, const char *start, const char *charset, const char *in, size_t len)
{
    const unsigned char *p = (const unsigned char *)in, *end = p + len;
    const unsigned short *table = NULL;
    int latin1 = 0;

    if (same(charset, "utf-8") || same(charset, "utf8")) {
        while (p < end)
            put_ucs(o, start, next_utf8(&p, end));
        return;
    }
    if (same(charset, "iso-8859-2")) table = latin2_to_ucs;
    else if (same(charset, "windows-1250") || same(charset, "cp1250")) table = cp1250_to_ucs;
    else if (same(charset, "iso-8859-1") || same(charset, "windows-1252")) latin1 = 1;
    for (; p < end; p++)
        put_ucs(o, start, *p < 128 ? *p : table ? table[*p - 128] : latin1 && *p >= 0xA0 ? *p : 0xFFFD);
}

void to_latin2(const char *charset, const char *in, size_t len, char *out, size_t cap)
{
    Out o;

    if (!cap)
        return;
    o.p = out;
    o.left = cap - 1;
    convert(&o, out, charset, in, len);
    *o.p = 0;
}

void utf8_to_latin2(const char *in, size_t len, char *out, size_t cap)
{
    to_latin2("utf-8", in, len, out, cap);
}

static int hex(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int b64(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

/* Parses "=?charset?Q?text?=" at `s`. Returns its end, or NULL when it is not an encoded word.
 * The decoded bytes are appended to buf. */
static const char *encoded_word(const char *s, char *charset, size_t cs_cap, char *buf, size_t *len, size_t cap)
{
    const char *p = s + 2, *text, *end;
    size_t n = 0;
    int enc;

    while (*p && *p != '?' && *p != '*' && *p != ' ' && n + 1 < cs_cap)
        charset[n++] = *p++;
    charset[n] = 0;
    if (*p == '*') /* language tag */
        while (*p && *p != '?')
            p++;
    if (!n || *p++ != '?')
        return NULL;
    enc = *p | 32;
    if ((enc != 'q' && enc != 'b') || p[1] != '?')
        return NULL;
    text = p + 2;
    for (end = text; *end && *end != '?'; end++)
        ;
    if (*end != '?' || end[1] != '=')
        return NULL;
    if (enc == 'q') {
        for (p = text; p < end && *len < cap; p++) {
            if (*p == '=' && end - p > 2 && hex(p[1]) >= 0 && hex(p[2]) >= 0) {
                buf[(*len)++] = (char)(hex(p[1]) << 4 | hex(p[2]));
                p += 2;
            } else
                buf[(*len)++] = *p == '_' ? ' ' : *p;
        }
    } else {
        unsigned long bits = 0;
        int have = 0;
        for (p = text; p < end && *len < cap; p++) {
            int v = b64(*p);
            if (v < 0)
                continue;
            bits = (bits << 6 | (unsigned)v) & 0xFFFFFF;
            have += 6;
            if (have >= 8) {
                have -= 8;
                buf[(*len)++] = (char)(bits >> have & 0xFF);
            }
        }
    }
    return end + 2;
}

void header_to_latin2(const char *in, char *out, size_t cap)
{
    char bytes[1024], charset[32], pending[32] = "";
    size_t len = 0;
    Out o;

    if (!cap)
        return;
    o.p = out;
    o.left = cap - 1;
    while (*in) {
        const char *next = NULL, *gap = in;

        if (len) /* white space between two encoded words is not part of the text */
            while (*gap == ' ' || *gap == '\t')
                gap++;
        if (gap[0] == '=' && gap[1] == '?') {
            char word[512];
            size_t n = 0;
            next = encoded_word(gap, charset, sizeof charset, word, &n, sizeof word);
            if (next) {
                /* A letter may be split between words, so words of one charset are joined first. */
                if (len && (!same(charset, pending) || len + n > sizeof bytes)) {
                    convert(&o, out, pending, bytes, len);
                    len = 0;
                }
                memcpy(bytes + len, word, n);
                len += n;
                for (n = 0; charset[n]; n++)
                    pending[n] = charset[n] >= 'A' && charset[n] <= 'Z' ? charset[n] + 32 : charset[n];
                pending[n] = 0;
                in = next;
                continue;
            }
        }
        if (len) {
            convert(&o, out, pending, bytes, len);
            len = 0;
        }
        /* Raw bytes in headers are UTF-8 today (RFC 6532). */
        {
            const unsigned char *p = (const unsigned char *)in;
            put_ucs(&o, out, next_utf8(&p, p + strlen(in)));
            in = (const char *)p;
        }
    }
    if (len)
        convert(&o, out, pending, bytes, len);
    *o.p = 0;
}

void latin2_to_ascii(const char *in, char *out, size_t cap)
{
    size_t n = 0, i;

    if (!cap)
        return;
    for (; *in && n + 1 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        char r = (char)c;
        if (c >= 128) {
            r = c == 0xB3 ? 'l' : c == 0xA3 ? 'L' : '?';
            for (i = 0; i < COUNT(composed); i++)
                if (composed[i][2] == c)
                    r = (char)composed[i][0];
        }
        out[n++] = r;
    }
    out[n] = 0;
}
