/* Append-only string buffer backed by an arena. */
#ifndef NCC_UTIL_STRBUF_H
#define NCC_UTIL_STRBUF_H

#include <stddef.h>

#include "util/arena.h"

typedef struct StrBuf {
    Arena *arena;
    char  *data;
    size_t len;
    size_t cap;
} StrBuf;

void  sb_init(StrBuf *sb, Arena *a);
void  sb_putc(StrBuf *sb, char c);
void  sb_write(StrBuf *sb, const char *s, size_t n);
void  sb_puts(StrBuf *sb, const char *s);
void  sb_printf(StrBuf *sb, const char *fmt, ...);

/* NUL-terminates the contents and returns the buffer. The pointer stays valid
   until the next append, which may move it. */
char *sb_str(StrBuf *sb);

/* NUL-terminates and returns an exact-size arena copy. */
char *sb_take(StrBuf *sb);

#endif /* NCC_UTIL_STRBUF_H */
