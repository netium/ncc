#include "testlib/test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag/diag.h"
#include "diag/source.h"
#include "util/arena.h"

typedef struct Cap {
    Arena  *arena;
    SrcMgr  src;
    Diag    diag;
    FILE   *fp;
    char   *buf;
    size_t  sz;
    uint32_t file_id;
} Cap;

static void cap_init(Cap *c, Arena *a, const char *text)
{
    c->arena = a;
    src_init(&c->src, a);
    c->file_id = src_add_buffer(&c->src, "t.c", text, strlen(text));
    src_prepare(src_file(&c->src, c->file_id), a, true);
    c->buf = NULL;
    c->sz = 0;
    c->fp = open_memstream(&c->buf, &c->sz);
    diag_init(&c->diag, a, &c->src, c->fp);
}

static char *cap_finish(Cap *c)
{
    fclose(c->fp);
    c->fp = NULL;
    char *s = arena_strndup(c->arena, c->buf, c->sz);
    free(c->buf);
    c->buf = NULL;
    c->sz = 0;
    return s;
}

/* Starts a new capture stream after cap_finish. */
static void cap_reopen(Cap *c)
{
    c->fp = open_memstream(&c->buf, &c->sz);
    c->diag.out = c->fp;
}

static SrcLoc at(Cap *c, uint32_t off)
{
    SrcLoc l;
    l.file = c->file_id;
    l.off = off;
    return l;
}

static int count_substr(const char *s, const char *sub)
{
    int n = 0;
    size_t len = strlen(sub);
    for (const char *p = s; (p = strstr(p, sub)) != NULL; p += len)
        n++;
    return n;
}

TEST(diag, error_format)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n  y = 1;\n");
    diag_report(&c.diag, ERR_UNDECLARED, at(&c, 9), "y");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out,
                 "t.c:2:3: error: use of undeclared identifier 'y'\n"
                 "  y = 1;\n"
                 "  ^\n");
    CHECK_EQ(c.diag.n_errors, 1);
    CHECK_EQ(c.diag.n_warnings, 0);
    CHECK(diag_has_errors(&c.diag));
    arena_destroy(a);
}

TEST(diag, warning_needs_wall)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    diag_report(&c.diag, WARN_UNUSED_VAR, at(&c, 4), "x");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out, "");
    CHECK_EQ(c.diag.n_warnings, 0);
    arena_destroy(a);
}

TEST(diag, wall_enables_warning)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    c.diag.wall = true;
    diag_report(&c.diag, WARN_UNUSED_VAR, at(&c, 4), "x");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out,
                 "t.c:1:5: warning: unused variable 'x'\n"
                 "int x;\n"
                 "    ^\n");
    CHECK_EQ(c.diag.n_warnings, 1);
    CHECK(!diag_has_errors(&c.diag));
    arena_destroy(a);
}

TEST(diag, w_suppresses_warnings)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    c.diag.wall = true;
    c.diag.no_warnings = true;
    diag_report(&c.diag, WARN_UNUSED_VAR, at(&c, 4), "x");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out, "");
    CHECK_EQ(c.diag.n_warnings, 0);
    arena_destroy(a);
}

TEST(diag, werror_promotes_warnings)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    c.diag.werror = true;
    diag_report(&c.diag, WARN_UNUSED_VAR, at(&c, 4), "x");
    char *out = cap_finish(&c);
    CHECK(strstr(out, ": error: unused variable 'x'") != NULL);
    CHECK_EQ(c.diag.n_errors, 1);
    CHECK_EQ(c.diag.n_warnings, 0);
    arena_destroy(a);
}

TEST(diag, note)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    diag_report(&c.diag, ERR_REDECL, at(&c, 4), "x");
    diag_report(&c.diag, NOTE_PREVIOUS_DECL, at(&c, 0));
    char *out = cap_finish(&c);
    CHECK(strstr(out, "t.c:1:1: note: previous declaration is here") != NULL);
    arena_destroy(a);
}

TEST(diag, free_form_note)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    diag_note(&c.diag, at(&c, 0), "custom %d", 7);
    char *out = cap_finish(&c);
    CHECK(strstr(out, "t.c:1:1: note: custom 7") != NULL);
    arena_destroy(a);
}

TEST(diag, range_is_underlined)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int xyz;\n");
    diag_report_range(&c.diag, ERR_UNDECLARED, at(&c, 4), at(&c, 7), "xyz");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out,
                 "t.c:1:5: error: use of undeclared identifier 'xyz'\n"
                 "int xyz;\n"
                 "    ^~~\n");
    arena_destroy(a);
}

TEST(diag, no_location)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    diag_report(&c.diag, ERR_FILE_OPEN, SRC_LOC_NONE, "x.c", "no such file");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out, "ncc: error: cannot open 'x.c': no such file\n");
    arena_destroy(a);
}

TEST(diag, error_limit)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    c.diag.error_limit = 2;
    for (int i = 0; i < 5; i++)
        diag_report(&c.diag, ERR_UNDECLARED, at(&c, 0), "y");
    char *out = cap_finish(&c);
    CHECK_EQ(count_substr(out, ": error: "), 2);
    CHECK(strstr(out, "too many errors emitted") != NULL);
    CHECK(c.diag.fatal);
    CHECK_EQ(c.diag.n_errors, 5);
    arena_destroy(a);
}

TEST(diag, capture_then_flush)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    c.diag.capture = true;
    diag_report(&c.diag, ERR_UNDECLARED, at(&c, 4), "x");
    diag_report(&c.diag, NOTE_PREVIOUS_DECL, at(&c, 0));
    char *before = cap_finish(&c);
    CHECK_STR_EQ(before, "");
    CHECK_EQ(vec_len(&c.diag.entries), 2);

    cap_reopen(&c);
    diag_flush(&c.diag);
    char *after = cap_finish(&c);
    CHECK_EQ(count_substr(after, ": error: "), 1);
    CHECK_EQ(count_substr(after, ": note: "), 1);
    CHECK_EQ(vec_len(&c.diag.entries), 0);
    arena_destroy(a);
}

TEST(diag, table_properties)
{
    CHECK(diag_kind_of(ERR_UNDECLARED) == DK_ERROR);
    CHECK(diag_kind_of(WARN_UNUSED_VAR) == DK_WARNING);
    CHECK(diag_kind_of(NOTE_PREVIOUS_DECL) == DK_NOTE);
    CHECK(diag_group_of(WARN_UNUSED_VAR) == DG_WALL);
    CHECK(diag_group_of(WARN_OVERRIDE_INIT) == DG_EXTRA);
    CHECK(diag_group_of(ERR_UNDECLARED) == DG_NONE);
    CHECK_STR_EQ(diag_id_name(ERR_UNDECLARED), "ERR_UNDECLARED");
}

TEST(diag, extra_group_needs_wextra)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "int x;\n");
    diag_report(&c.diag, WARN_OVERRIDE_INIT, at(&c, 0));
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out, "");
    c.diag.wextra = true;
    cap_reopen(&c);
    diag_report(&c.diag, WARN_OVERRIDE_INIT, at(&c, 0));
    out = cap_finish(&c);
    CHECK(strstr(out, "overrides a previous initializer") != NULL);
    arena_destroy(a);
}

TEST(diag, caret_keeps_tabs)
{
    Arena *a = arena_create(0);
    Cap c;
    cap_init(&c, a, "\tint x;\n");
    diag_report(&c.diag, ERR_UNDECLARED, at(&c, 5), "x");
    char *out = cap_finish(&c);
    CHECK_STR_EQ(out,
                 "t.c:1:6: error: use of undeclared identifier 'x'\n"
                 "\tint x;\n"
                 "\t    ^\n");
    arena_destroy(a);
}

void register_diag_tests(TestRegistry *r)
{
    TEST_ADD(r, diag, error_format);
    TEST_ADD(r, diag, warning_needs_wall);
    TEST_ADD(r, diag, wall_enables_warning);
    TEST_ADD(r, diag, w_suppresses_warnings);
    TEST_ADD(r, diag, werror_promotes_warnings);
    TEST_ADD(r, diag, note);
    TEST_ADD(r, diag, free_form_note);
    TEST_ADD(r, diag, range_is_underlined);
    TEST_ADD(r, diag, no_location);
    TEST_ADD(r, diag, error_limit);
    TEST_ADD(r, diag, capture_then_flush);
    TEST_ADD(r, diag, table_properties);
    TEST_ADD(r, diag, extra_group_needs_wextra);
    TEST_ADD(r, diag, caret_keeps_tabs);
}
