/* Open-addressing hash map. Keys are either opaque pointers (interned
   strings, so pointer equality is enough) or NUL-terminated strings compared
   by content. Entries are never deleted. */
#ifndef NCC_UTIL_HASHMAP_H
#define NCC_UTIL_HASHMAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util/arena.h"

typedef struct MapEntry {
    const void *key;
    uint32_t    klen; /* string keys only */
    uint64_t    hash;
    void       *val;
} MapEntry;

typedef struct HashMap {
    Arena    *arena;
    MapEntry *entries;
    size_t    cap; /* power of two, or 0 */
    size_t    len;
    bool      str_keys;
} HashMap;

void   map_init(HashMap *m, Arena *a, bool str_keys);

/* Pointer-keyed access. */
void  *map_get(const HashMap *m, const void *key);
void   map_put(HashMap *m, const void *key, void *val);

/* String-keyed access; the key need not be NUL-terminated. */
void  *map_get_str(const HashMap *m, const char *s, size_t len);
void   map_put_str(HashMap *m, const char *s, size_t len, void *val);

size_t map_len(const HashMap *m);

#endif /* NCC_UTIL_HASHMAP_H */
