#include "util/strbuf.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void sb_init(StrBuf *sb, Arena *a)
{
    sb->arena = a;
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static void sb_reserve(StrBuf *sb, size_t extra)
{
    size_t need = sb->len + extra + 1;
    if (need <= sb->cap)
        return;
    size_t ncap = sb->cap ? sb->cap * 2 : 64;
    while (ncap < need)
        ncap *= 2;
    char *nd = (char *)arena_alloc(sb->arena, ncap, 1);
    if (sb->len)
        memcpy(nd, sb->data, sb->len);
    sb->data = nd;
    sb->cap = ncap;
}

void sb_putc(StrBuf *sb, char c)
{
    sb_reserve(sb, 1);
    sb->data[sb->len++] = c;
}

void sb_write(StrBuf *sb, const char *s, size_t n)
{
    if (n == 0)
        return;
    sb_reserve(sb, n);
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
}

void sb_puts(StrBuf *sb, const char *s)
{
    sb_write(sb, s, strlen(s));
}

void sb_printf(StrBuf *sb, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        sb_reserve(sb, (size_t)n);
        vsnprintf(sb->data + sb->len, (size_t)n + 1, fmt, ap2);
        sb->len += (size_t)n;
    }
    va_end(ap2);
}

char *sb_str(StrBuf *sb)
{
    sb_reserve(sb, 0);
    sb->data[sb->len] = '\0';
    return sb->data;
}

char *sb_take(StrBuf *sb)
{
    char *copy = arena_strndup(sb->arena, sb->data ? sb->data : "", sb->len);
    sb->len = 0;
    return copy;
}
