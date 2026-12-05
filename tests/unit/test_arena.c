#include "testlib/test.h"

#include <stdint.h>
#include <string.h>

#include "util/arena.h"

TEST(arena, alloc_is_zeroed)
{
    Arena *a = arena_create(0);
    unsigned char *p = (unsigned char *)arena_alloc(a, 100, 1);
    REQUIRE(p != NULL);
    for (int i = 0; i < 100; i++)
        CHECK_EQ(p[i], 0);
    arena_destroy(a);
}

TEST(arena, alignment_is_honoured)
{
    Arena *a = arena_create(0);
    for (int i = 0; i < 1000; i++) {
        void *p = arena_alloc(a, (size_t)(1 + i % 7), 16);
        CHECK_EQ((uintptr_t)p % 16, 0);
    }
    void *p32 = arena_alloc(a, 3, 32);
    CHECK_EQ((uintptr_t)p32 % 32, 0);
    void *p8 = arena_alloc(a, 1, 8);
    CHECK_EQ((uintptr_t)p8 % 8, 0);
    arena_destroy(a);
}

TEST(arena, allocations_do_not_overlap)
{
    Arena *a = arena_create(1024); /* small chunks force many of them */
    char *prev = NULL;
    size_t prev_size = 0;
    for (int i = 0; i < 5000; i++) {
        size_t n = (size_t)(i % 64) + 1;
        char *p = (char *)arena_alloc(a, n, 1);
        memset(p, 0x5a, n);
        if (prev)
            for (size_t k = 0; k < prev_size; k++)
                CHECK_EQ(prev[k], 0x5a);
        prev = p;
        prev_size = n;
    }
    arena_destroy(a);
}

TEST(arena, large_allocation)
{
    Arena *a = arena_create(0);
    size_t n = 1024 * 1024;
    char *p = (char *)arena_alloc(a, n, 8);
    REQUIRE(p != NULL);
    memset(p, 1, n);
    CHECK_EQ(p[0], 1);
    CHECK_EQ(p[n - 1], 1);
    arena_destroy(a);
}

TEST(arena, string_helpers)
{
    Arena *a = arena_create(0);
    CHECK_STR_EQ(arena_strdup(a, "hello"), "hello");
    CHECK_STR_EQ(arena_strndup(a, "hello world", 5), "hello");
    CHECK_STR_EQ(arena_strndup(a, "x", 0), "");
    CHECK_STR_EQ(arena_printf(a, "%s=%d", "x", 42), "x=42");
    char *big = arena_printf(a, "%01000d", 7);
    CHECK_EQ(strlen(big), 1000);
    CHECK_EQ(big[999], '7');
    arena_destroy(a);
}

TEST(arena, bytes_used_grows)
{
    Arena *a = arena_create(0);
    size_t before = arena_bytes_used(a);
    arena_alloc(a, 100000, 8);
    CHECK(arena_bytes_used(a) > before);
    arena_destroy(a);
}

void register_arena_tests(TestRegistry *r)
{
    TEST_ADD(r, arena, alloc_is_zeroed);
    TEST_ADD(r, arena, alignment_is_honoured);
    TEST_ADD(r, arena, allocations_do_not_overlap);
    TEST_ADD(r, arena, large_allocation);
    TEST_ADD(r, arena, string_helpers);
    TEST_ADD(r, arena, bytes_used_grows);
}
