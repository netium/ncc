#include "testlib/test.h"

#include <string.h>

#include "diag/source.h"
#include "util/arena.h"

static SrcLoc loc_of(uint32_t file, uint32_t off)
{
    SrcLoc l;
    l.file = file;
    l.off = off;
    return l;
}

TEST(source, line_and_column)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *text = "abc\ndef\n\nghi";
    uint32_t id = src_add_buffer(&m, "t.c", text, strlen(text));
    src_prepare(src_file(&m, id), a, true);

    const char *file;
    unsigned line, col;
    src_locate(&m, loc_of(id, 0), &file, &line, &col);
    CHECK_STR_EQ(file, "t.c");
    CHECK_EQ(line, 1);
    CHECK_EQ(col, 1);
    src_locate(&m, loc_of(id, 2), &file, &line, &col);
    CHECK_EQ(line, 1);
    CHECK_EQ(col, 3);
    src_locate(&m, loc_of(id, 4), &file, &line, &col);
    CHECK_EQ(line, 2);
    CHECK_EQ(col, 1);
    src_locate(&m, loc_of(id, 8), &file, &line, &col);
    CHECK_EQ(line, 3);
    CHECK_EQ(col, 1);
    src_locate(&m, loc_of(id, 11), &file, &line, &col);
    CHECK_EQ(line, 4);
    CHECK_EQ(col, 3);
    arena_destroy(a);
}

TEST(source, line_text)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *text = "int x;\n  return 1;\n";
    uint32_t id = src_add_buffer(&m, "t.c", text, strlen(text));
    src_prepare(src_file(&m, id), a, true);
    size_t len = 0;
    const char *l1 = src_line_text(&m, loc_of(id, 2), &len);
    CHECK_EQ(len, 6);
    CHECK(memcmp(l1, "int x;", 6) == 0);
    const char *l2 = src_line_text(&m, loc_of(id, 10), &len);
    CHECK_EQ(len, 11);
    CHECK(memcmp(l2, "  return 1;", 11) == 0);
    arena_destroy(a);
}

TEST(source, line_splicing)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *text = "ab\\\ncd\n";
    uint32_t id = src_add_buffer(&m, "t.c", text, strlen(text));
    SrcFile *f = src_file(&m, id);
    src_prepare(f, a, true);
    CHECK_EQ(f->clean_len, 5);
    CHECK(memcmp(f->clean, "abcd\n", 5) == 0);

    const char *file;
    unsigned line, col;
    src_locate(&m, loc_of(id, 2), &file, &line, &col); /* 'c' */
    CHECK_EQ(line, 2);
    CHECK_EQ(col, 1);
    src_locate(&m, loc_of(id, 3), &file, &line, &col); /* 'd' */
    CHECK_EQ(line, 2);
    CHECK_EQ(col, 2);
    arena_destroy(a);
}

TEST(source, trigraphs)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    /* "?\?=" spells "??=" without forming a trigraph in this source file. */
    const char *text = "?\?=define X ?\?(1?\?)\n";
    uint32_t id = src_add_buffer(&m, "t.c", text, strlen(text));
    SrcFile *f = src_file(&m, id);
    src_prepare(f, a, true);
    CHECK_STR_EQ(f->clean, "#define X [1]\n");

    src_prepare(f, a, false); /* already prepared: unchanged */
    CHECK_STR_EQ(f->clean, "#define X [1]\n");

    uint32_t id2 = src_add_buffer(&m, "u.c", text, strlen(text));
    SrcFile *g = src_file(&m, id2);
    src_prepare(g, a, false);
    CHECK_STR_EQ(g->clean, text); /* disabled: text is untouched */
    arena_destroy(a);
}

TEST(source, trigraph_then_splice)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *text = "a?\?/\nb\n";
    uint32_t id = src_add_buffer(&m, "t.c", text, strlen(text));
    SrcFile *f = src_file(&m, id);
    src_prepare(f, a, true);
    CHECK_STR_EQ(f->clean, "ab\n");
    arena_destroy(a);
}

TEST(source, line_remap)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *text = "a\nb\nc\n";
    uint32_t id = src_add_buffer(&m, "t.c", text, strlen(text));
    SrcFile *f = src_file(&m, id);
    src_prepare(f, a, true);
    src_add_line_remap(f, a, 2, 100, "virtual.c");

    const char *file;
    unsigned line, col;
    src_locate(&m, loc_of(id, 0), &file, &line, &col);
    CHECK_STR_EQ(file, "t.c");
    CHECK_EQ(line, 1);
    src_locate(&m, loc_of(id, 2), &file, &line, &col); /* 'b' */
    CHECK_STR_EQ(file, "virtual.c");
    CHECK_EQ(line, 100);
    CHECK_EQ(col, 1);
    src_locate(&m, loc_of(id, 4), &file, &line, &col); /* 'c' */
    CHECK_STR_EQ(file, "virtual.c");
    CHECK_EQ(line, 101);
    arena_destroy(a);
}

TEST(source, unknown_file)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *file;
    unsigned line, col;
    src_locate(&m, SRC_LOC_NONE, &file, &line, &col);
    CHECK(file == NULL);
    CHECK_EQ(line, 0);
    arena_destroy(a);
}

TEST(source, path_dir)
{
    Arena *a = arena_create(0);
    CHECK_STR_EQ(src_path_dir(a, "/a/b/c.c"), "/a/b/");
    CHECK_STR_EQ(src_path_dir(a, "c.c"), "");
    CHECK_STR_EQ(src_path_dir(a, "/c.c"), "/");
    arena_destroy(a);
}

TEST(source, file_without_trailing_newline)
{
    Arena *a = arena_create(0);
    SrcMgr m;
    src_init(&m, a);
    const char *text = "x";
    uint32_t id = src_add_buffer(&m, "t.c", text, 1);
    SrcFile *f = src_file(&m, id);
    src_prepare(f, a, true);
    CHECK_EQ(f->clean_len, 1);
    size_t len = 0;
    const char *l = src_line_text(&m, loc_of(id, 0), &len);
    CHECK_EQ(len, 1);
    CHECK_EQ(l[0], 'x');
    arena_destroy(a);
}

void register_source_tests(TestRegistry *r)
{
    TEST_ADD(r, source, line_and_column);
    TEST_ADD(r, source, line_text);
    TEST_ADD(r, source, line_splicing);
    TEST_ADD(r, source, trigraphs);
    TEST_ADD(r, source, trigraph_then_splice);
    TEST_ADD(r, source, line_remap);
    TEST_ADD(r, source, unknown_file);
    TEST_ADD(r, source, path_dir);
    TEST_ADD(r, source, file_without_trailing_newline);
}
