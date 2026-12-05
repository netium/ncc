#include "testlib/test.h"

#include <string.h>

#include "util/arena.h"
#include "util/vec.h"

TEST(vec, push_and_get)
{
    Arena *a = arena_create(0);
    Vec v;
    vec_init(&v, a, sizeof(int));
    for (int i = 0; i < 10; i++)
        vec_push_val(&v, int, i * 3);
    CHECK_EQ(vec_len(&v), 10);
    for (int i = 0; i < 10; i++)
        CHECK_EQ(vec_get(&v, int, (size_t)i), i * 3);
    CHECK_EQ(vec_last(&v, int), 27);
    arena_destroy(a);
}

TEST(vec, new_elements_are_zeroed)
{
    Arena *a = arena_create(0);
    Vec v;
    vec_init(&v, a, sizeof(long long));
    long long *p = (long long *)vec_push(&v);
    CHECK_EQ(*p, 0);
    arena_destroy(a);
}

TEST(vec, growth_preserves_contents)
{
    Arena *a = arena_create(0);
    Vec v;
    vec_init(&v, a, sizeof(int));
    for (int i = 0; i < 10000; i++)
        vec_push_val(&v, int, i);
    CHECK_EQ(vec_len(&v), 10000);
    bool ok = true;
    for (int i = 0; i < 10000; i++)
        if (vec_get(&v, int, (size_t)i) != i)
            ok = false;
    CHECK(ok);
    arena_destroy(a);
}

TEST(vec, structs_and_clear)
{
    typedef struct {
        int   x;
        char  name[8];
        void *p;
    } Item;
    Arena *a = arena_create(0);
    Vec v;
    vec_init(&v, a, sizeof(Item));
    for (int i = 0; i < 100; i++) {
        Item *it = (Item *)vec_push(&v);
        it->x = i;
        strcpy(it->name, "abc");
    }
    CHECK_EQ(vec_get(&v, Item, 99).x, 99);
    CHECK_STR_EQ(vec_get(&v, Item, 50).name, "abc");
    vec_clear(&v);
    CHECK_EQ(vec_len(&v), 0);
    vec_push_val(&v, Item, ((Item){ 7, "z", NULL }));
    CHECK_EQ(vec_len(&v), 1);
    CHECK_EQ(vec_get(&v, Item, 0).x, 7);
    arena_destroy(a);
}

TEST(vec, reserve)
{
    Arena *a = arena_create(0);
    Vec v;
    vec_init(&v, a, sizeof(int));
    vec_reserve(&v, 1000);
    CHECK(v.cap >= 1000);
    const void *before = v.data;
    for (int i = 0; i < 1000; i++)
        vec_push_val(&v, int, i);
    CHECK(v.data == before); /* no reallocation was needed */
    arena_destroy(a);
}

void register_vec_tests(TestRegistry *r)
{
    TEST_ADD(r, vec, push_and_get);
    TEST_ADD(r, vec, new_elements_are_zeroed);
    TEST_ADD(r, vec, growth_preserves_contents);
    TEST_ADD(r, vec, structs_and_clear);
    TEST_ADD(r, vec, reserve);
}
