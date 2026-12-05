#include "testlib/test.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "util/arena.h"
#include "util/hashmap.h"

TEST(hashmap, pointer_keys)
{
    Arena *a = arena_create(0);
    HashMap m;
    map_init(&m, a, false);
    int keys[100];
    for (int i = 0; i < 100; i++) {
        keys[i] = i;
        map_put(&m, &keys[i], (void *)(intptr_t)(i + 1));
    }
    CHECK_EQ(map_len(&m), 100);
    for (int i = 0; i < 100; i++)
        CHECK_EQ((intptr_t)map_get(&m, &keys[i]), i + 1);
    CHECK(map_get(&m, &keys[0]) != NULL);
    int other = 0;
    CHECK(map_get(&m, &other) == NULL);
    arena_destroy(a);
}

TEST(hashmap, pointer_keys_overwrite)
{
    Arena *a = arena_create(0);
    HashMap m;
    map_init(&m, a, false);
    int k = 1;
    map_put(&m, &k, (void *)(intptr_t)10);
    map_put(&m, &k, (void *)(intptr_t)20);
    CHECK_EQ(map_len(&m), 1);
    CHECK_EQ((intptr_t)map_get(&m, &k), 20);
    arena_destroy(a);
}

TEST(hashmap, string_keys)
{
    Arena *a = arena_create(0);
    HashMap m;
    map_init(&m, a, true);
    char buf[32];
    for (int i = 0; i < 500; i++) {
        snprintf(buf, sizeof buf, "key_%d", i);
        map_put_str(&m, buf, strlen(buf), (void *)(intptr_t)(i * 7));
    }
    CHECK_EQ(map_len(&m), 500);
    for (int i = 0; i < 500; i++) {
        snprintf(buf, sizeof buf, "key_%d", i);
        CHECK_EQ((intptr_t)map_get_str(&m, buf, strlen(buf)), i * 7);
    }
    CHECK(map_get_str(&m, "key_500", 7) == NULL);
    CHECK(map_get_str(&m, "key_", 4) == NULL); /* prefix must not match */
    arena_destroy(a);
}

TEST(hashmap, string_keys_with_length)
{
    Arena *a = arena_create(0);
    HashMap m;
    map_init(&m, a, true);
    map_put_str(&m, "abcdef", 3, (void *)(intptr_t)1);
    CHECK_EQ((intptr_t)map_get_str(&m, "abc", 3), 1);
    CHECK(map_get_str(&m, "abcdef", 6) == NULL);
    CHECK(map_get_str(&m, "ab", 2) == NULL);
    arena_destroy(a);
}

TEST(hashmap, empty_map)
{
    Arena *a = arena_create(0);
    HashMap m;
    map_init(&m, a, true);
    CHECK(map_get_str(&m, "x", 1) == NULL);
    CHECK_EQ(map_len(&m), 0);
    arena_destroy(a);
}

void register_hashmap_tests(TestRegistry *r)
{
    TEST_ADD(r, hashmap, pointer_keys);
    TEST_ADD(r, hashmap, pointer_keys_overwrite);
    TEST_ADD(r, hashmap, string_keys);
    TEST_ADD(r, hashmap, string_keys_with_length);
    TEST_ADD(r, hashmap, empty_map);
}
