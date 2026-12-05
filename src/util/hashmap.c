#include "util/hashmap.h"

#include <string.h>

#define MAP_MIN_CAP 16

static uint64_t mix64(uint64_t x)
{
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

static uint64_t hash_bytes(const char *s, size_t len)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (unsigned char)s[i];
        h *= 0x100000001b3ULL;
    }
    return mix64(h);
}

static uint64_t hash_ptr(const void *p)
{
    return mix64((uint64_t)(uintptr_t)p);
}

void map_init(HashMap *m, Arena *a, bool str_keys)
{
    m->arena = a;
    m->entries = NULL;
    m->cap = 0;
    m->len = 0;
    m->str_keys = str_keys;
}

static bool entry_matches(const HashMap *m, const MapEntry *e, const void *key,
                          size_t klen, uint64_t hash)
{
    if (e->hash != hash)
        return false;
    if (m->str_keys)
        return e->klen == klen && memcmp(e->key, key, klen) == 0;
    return e->key == key;
}

static MapEntry *map_find(const HashMap *m, const void *key, size_t klen,
                          uint64_t hash)
{
    if (m->cap == 0)
        return NULL;
    size_t mask = m->cap - 1;
    size_t i = (size_t)hash & mask;
    for (;;) {
        MapEntry *e = &m->entries[i];
        if (!e->key)
            return NULL;
        if (entry_matches(m, e, key, klen, hash))
            return e;
        i = (i + 1) & mask;
    }
}

static void map_grow(HashMap *m)
{
    size_t ncap = m->cap ? m->cap * 2 : MAP_MIN_CAP;
    MapEntry *ne = (MapEntry *)arena_alloc(m->arena, ncap * sizeof(MapEntry), 8);
    size_t mask = ncap - 1;
    for (size_t i = 0; i < m->cap; i++) {
        MapEntry *old = &m->entries[i];
        if (!old->key)
            continue;
        size_t j = (size_t)old->hash & mask;
        while (ne[j].key)
            j = (j + 1) & mask;
        ne[j] = *old;
    }
    m->entries = ne;
    m->cap = ncap;
}

static void map_insert(HashMap *m, const void *key, size_t klen, uint64_t hash,
                       void *val)
{
    if (m->len * 4 >= m->cap * 3)
        map_grow(m);
    size_t mask = m->cap - 1;
    size_t i = (size_t)hash & mask;
    for (;;) {
        MapEntry *e = &m->entries[i];
        if (!e->key) {
            e->key = key;
            e->klen = (uint32_t)klen;
            e->hash = hash;
            e->val = val;
            m->len++;
            return;
        }
        if (entry_matches(m, e, key, klen, hash)) {
            e->val = val;
            return;
        }
        i = (i + 1) & mask;
    }
}

void *map_get(const HashMap *m, const void *key)
{
    MapEntry *e = map_find(m, key, 0, hash_ptr(key));
    return e ? e->val : NULL;
}

void map_put(HashMap *m, const void *key, void *val)
{
    map_insert(m, key, 0, hash_ptr(key), val);
}

void *map_get_str(const HashMap *m, const char *s, size_t len)
{
    MapEntry *e = map_find(m, s, len, hash_bytes(s, len));
    return e ? e->val : NULL;
}

void map_put_str(HashMap *m, const char *s, size_t len, void *val)
{
    map_insert(m, s, len, hash_bytes(s, len), val);
}

size_t map_len(const HashMap *m)
{
    return m->len;
}
