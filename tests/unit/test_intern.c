#include "testlib/test.h"

#include <stdio.h>
#include <string.h>

#include "util/arena.h"
#include "util/intern.h"

TEST(intern, equal_strings_share_a_pointer)
{
    Arena *a = arena_create(0);
    InternTable t;
    intern_init(&t, a);
    const char *x = intern(&t, "hello", 5);
    char buf[8];
    memcpy(buf, "hello", 5);
    const char *y = intern(&t, buf, 5);
    CHECK(x == y);
    CHECK_STR_EQ(x, "hello");
    arena_destroy(a);
}

TEST(intern, different_strings_differ)
{
    Arena *a = arena_create(0);
    InternTable t;
    intern_init(&t, a);
    const char *x = intern_cstr(&t, "abc");
    const char *y = intern_cstr(&t, "abd");
    const char *z = intern_cstr(&t, "ab");
    CHECK(x != y);
    CHECK(x != z);
    CHECK_STR_EQ(z, "ab");
    arena_destroy(a);
}

TEST(intern, length_is_part_of_the_key)
{
    Arena *a = arena_create(0);
    InternTable t;
    intern_init(&t, a);
    const char *x = intern(&t, "abcdef", 6);
    const char *y = intern(&t, "abcdef", 3);
    CHECK(x != y);
    CHECK_STR_EQ(y, "abc");
    arena_destroy(a);
}

TEST(intern, embedded_nul)
{
    Arena *a = arena_create(0);
    InternTable t;
    intern_init(&t, a);
    const char *x = intern(&t, "a\0b", 3);
    const char *y = intern(&t, "a\0c", 3);
    CHECK(x != y);
    CHECK_EQ(x[1], 0);
    CHECK_EQ(x[2], 'b');
    arena_destroy(a);
}

TEST(intern, many_strings)
{
    Arena *a = arena_create(0);
    InternTable t;
    intern_init(&t, a);
    char buf[32];
    const char *first[1000];
    for (int i = 0; i < 1000; i++) {
        snprintf(buf, sizeof buf, "ident_%d", i);
        first[i] = intern_cstr(&t, buf);
    }
    for (int i = 0; i < 1000; i++) {
        snprintf(buf, sizeof buf, "ident_%d", i);
        CHECK(intern_cstr(&t, buf) == first[i]);
    }
    arena_destroy(a);
}

void register_intern_tests(TestRegistry *r)
{
    TEST_ADD(r, intern, equal_strings_share_a_pointer);
    TEST_ADD(r, intern, different_strings_differ);
    TEST_ADD(r, intern, length_is_part_of_the_key);
    TEST_ADD(r, intern, embedded_nul);
    TEST_ADD(r, intern, many_strings);
}
