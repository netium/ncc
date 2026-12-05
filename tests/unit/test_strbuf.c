#include "testlib/test.h"

#include <string.h>

#include "util/arena.h"
#include "util/strbuf.h"

TEST(strbuf, append_and_read)
{
    Arena *a = arena_create(0);
    StrBuf sb;
    sb_init(&sb, a);
    sb_puts(&sb, "hello");
    sb_putc(&sb, ' ');
    sb_write(&sb, "world", 5);
    CHECK_STR_EQ(sb_str(&sb), "hello world");
    CHECK_EQ(sb.len, 11);
    arena_destroy(a);
}

TEST(strbuf, printf)
{
    Arena *a = arena_create(0);
    StrBuf sb;
    sb_init(&sb, a);
    sb_printf(&sb, "%d + %d = %d", 2, 3, 5);
    sb_printf(&sb, " [%s]", "ok");
    CHECK_STR_EQ(sb_str(&sb), "2 + 3 = 5 [ok]");
    arena_destroy(a);
}

TEST(strbuf, growth_across_chunks)
{
    Arena *a = arena_create(0);
    StrBuf sb;
    sb_init(&sb, a);
    for (int i = 0; i < 20000; i++)
        sb_putc(&sb, (char)('a' + i % 26));
    CHECK_EQ(sb.len, 20000);
    const char *s = sb_str(&sb);
    CHECK_EQ(s[0], 'a');
    CHECK_EQ(s[25], 'z');
    CHECK_EQ(s[26], 'a');
    CHECK_EQ(s[19999], 'a' + 19999 % 26);
    arena_destroy(a);
}

TEST(strbuf, take_returns_copy)
{
    Arena *a = arena_create(0);
    StrBuf sb;
    sb_init(&sb, a);
    sb_puts(&sb, "first");
    char *copy = sb_take(&sb);
    CHECK_STR_EQ(copy, "first");
    CHECK_EQ(sb.len, 0);
    sb_puts(&sb, "second");
    CHECK_STR_EQ(sb_str(&sb), "second");
    CHECK_STR_EQ(copy, "first"); /* the copy is independent */
    arena_destroy(a);
}

TEST(strbuf, empty)
{
    Arena *a = arena_create(0);
    StrBuf sb;
    sb_init(&sb, a);
    CHECK_STR_EQ(sb_str(&sb), "");
    CHECK_STR_EQ(sb_take(&sb), "");
    arena_destroy(a);
}

void register_strbuf_tests(TestRegistry *r)
{
    TEST_ADD(r, strbuf, append_and_read);
    TEST_ADD(r, strbuf, printf);
    TEST_ADD(r, strbuf, growth_across_chunks);
    TEST_ADD(r, strbuf, take_returns_copy);
    TEST_ADD(r, strbuf, empty);
}
