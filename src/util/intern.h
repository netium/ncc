/* String interning: equal strings map to one pointer. */
#ifndef NCC_UTIL_INTERN_H
#define NCC_UTIL_INTERN_H

#include <stddef.h>

#include "util/arena.h"
#include "util/hashmap.h"

typedef struct InternTable {
    Arena   *arena;
    HashMap  map;
} InternTable;

void        intern_init(InternTable *t, Arena *a);

/* Returns the unique NUL-terminated copy of s[0..len). */
const char *intern(InternTable *t, const char *s, size_t len);
const char *intern_cstr(InternTable *t, const char *s);

#endif /* NCC_UTIL_INTERN_H */
