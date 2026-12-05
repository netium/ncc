#include "util/arena.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Chunk {
    struct Chunk *next;
    size_t        cap;
    size_t        used;
} Chunk;

struct Arena {
    Chunk *head;
    size_t next_size;
    size_t total;
};

#define ARENA_DEFAULT_CHUNK ((size_t)64 * 1024)
#define ARENA_MAX_CHUNK     ((size_t)4 * 1024 * 1024)
#define ARENA_HDR           ((sizeof(Chunk) + 15) & ~(size_t)15)

static void arena_oom(void)
{
    fprintf(stderr, "ncc: out of memory\n");
    exit(1);
}

static char *chunk_data(Chunk *c)
{
    return (char *)c + ARENA_HDR;
}

Arena *arena_create(size_t first_chunk_size)
{
    Arena *a = (Arena *)calloc(1, sizeof *a);
    if (!a)
        arena_oom();
    a->next_size = first_chunk_size ? first_chunk_size : ARENA_DEFAULT_CHUNK;
    return a;
}

static Chunk *arena_new_chunk(Arena *a, size_t need)
{
    size_t cap = a->next_size;
    if (cap < need)
        cap = need;
    Chunk *c = (Chunk *)malloc(ARENA_HDR + cap);
    if (!c)
        arena_oom();
    c->next = a->head;
    c->cap = cap;
    c->used = 0;
    a->head = c;
    a->total += ARENA_HDR + cap;
    if (a->next_size < ARENA_MAX_CHUNK)
        a->next_size *= 2;
    return c;
}

void *arena_alloc(Arena *a, size_t size, size_t align)
{
    if (align == 0)
        align = 1;
    Chunk *c = a->head;
    size_t off = 0;
    if (c) {
        uintptr_t base = (uintptr_t)chunk_data(c);
        uintptr_t cur = base + c->used;
        uintptr_t aligned = (cur + align - 1) & ~(uintptr_t)(align - 1);
        off = (size_t)(aligned - base);
        if (off + size > c->cap)
            c = NULL;
    }
    if (!c) {
        c = arena_new_chunk(a, size + align);
        uintptr_t base = (uintptr_t)chunk_data(c);
        off = (size_t)((align - (base % align)) % align);
    }
    c->used = off + size;
    void *p = chunk_data(c) + off;
    memset(p, 0, size);
    return p;
}

void *arena_calloc(Arena *a, size_t size)
{
    return arena_alloc(a, size, 8);
}

char *arena_strdup(Arena *a, const char *s)
{
    return arena_strndup(a, s, strlen(s));
}

char *arena_strndup(Arena *a, const char *s, size_t n)
{
    char *p = (char *)arena_alloc(a, n + 1, 1);
    if (n)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

char *arena_printf(Arena *a, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return arena_strdup(a, "");
    }
    char *p = (char *)arena_alloc(a, (size_t)n + 1, 1);
    vsnprintf(p, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    return p;
}

size_t arena_bytes_used(const Arena *a)
{
    return a->total;
}

void arena_destroy(Arena *a)
{
    if (!a)
        return;
    Chunk *c = a->head;
    while (c) {
        Chunk *next = c->next;
        free(c);
        c = next;
    }
    free(a);
}
