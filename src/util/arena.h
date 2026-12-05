/* Arena allocator: bump allocation, everything released at once. */
#ifndef NCC_UTIL_ARENA_H
#define NCC_UTIL_ARENA_H

#include <stddef.h>

typedef struct Arena Arena;

/* first_chunk_size == 0 selects the default (64 KiB). */
Arena  *arena_create(size_t first_chunk_size);

/* Returns zeroed memory. align must be a power of two; 0 means 1. */
void   *arena_alloc(Arena *a, size_t size, size_t align);

/* Zeroed memory with 8-byte alignment. */
void   *arena_calloc(Arena *a, size_t size);

char   *arena_strdup(Arena *a, const char *s);
char   *arena_strndup(Arena *a, const char *s, size_t n);
char   *arena_printf(Arena *a, const char *fmt, ...);

/* Total bytes obtained from the system, headers included. */
size_t  arena_bytes_used(const Arena *a);

void    arena_destroy(Arena *a);

#endif /* NCC_UTIL_ARENA_H */
