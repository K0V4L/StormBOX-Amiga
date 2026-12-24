/* Text conversion to ISO 8859-2, the character set of the Retro font. Portable C. */
#ifndef CHARSET_H
#define CHARSET_H
#include <stddef.h>

/* All functions write at most cap-1 bytes and always end the text with a zero byte. */
void utf8_to_latin2(const char *in, size_t len, char *out, size_t cap);
/* `charset` as named in a mail header. Unknown ones keep ASCII and turn the rest into '?'. */
void to_latin2(const char *charset, const char *in, size_t len, char *out, size_t cap);
/* Decodes an unfolded header value, including RFC 2047 encoded words. */
void header_to_latin2(const char *in, char *out, size_t cap);
/* ISO 8859-2 to plain ASCII, for reports read outside the Amiga. */
void latin2_to_ascii(const char *in, char *out, size_t cap);
#endif
