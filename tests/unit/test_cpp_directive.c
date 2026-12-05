#include "testlib/test.h"
#include "testlib/helpers.h"
#include "testlib/testutil.h"

#include <stdio.h>
#include <stdlib.h>

#include "ctx.h"

#define PP(text, expect) CHECK_STR_EQ(pp_text(ctx, (text), NULL), (expect))

typedef struct Cap {
    CompilerContext *ctx;
    FILE            *fp;
    char            *buf;
    size_t           sz;
} Cap;

static void cap_init(Cap *c)
{
    c->buf = NULL;
    c->sz = 0;
    c->fp = open_memstream(&c->buf, &c->sz);
    c->ctx = ctx_create(c->fp);
}

static char *cap_finish(Cap *c, Arena *arena)
{
    fclose(c->fp);
    char *s = arena_strndup(arena, c->buf, c->sz);
    free(c->buf);
    c->buf = NULL;
    return s;
}

TEST(cpp_directive, ifdef_ifndef_else)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define A\n#ifdef A\nT\n#else\nF\n#endif", "T");
    PP("#ifdef B\nT\n#else\nF\n#endif", "F");
    PP("#ifndef B\nT\n#else\nF\n#endif", "T");
    PP("#define A\n#ifndef A\nT\n#else\nF\n#endif", "F");
    PP("#define A\n#ifdef A\n#ifdef B\nX\n#else\nY\n#endif\n#endif", "Y");
    ctx_destroy(ctx);
}

TEST(cpp_directive, elif_chain)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#if 0\nA\n#elif 0\nB\n#elif 1\nC\n#else\nD\n#endif", "C");
    PP("#if 1\nA\n#elif 1\nB\n#else\nC\n#endif", "A");
    PP("#if 0\nA\n#elif 0\nB\n#else\nC\n#endif", "C");
    ctx_destroy(ctx);
}

TEST(cpp_directive, skipped_groups_are_not_processed)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#if 0\n#define A 1\nA\n#endif\nA", "A");
    PP("#if 0\n#foo\n#include <nonexistent.h>\n#endif\nok", "ok");
    PP("#if 0\n#if 1\nX\n#endif\n#endif\nY", "Y");
    PP("#if 0\n'unterminated\n#endif\nZ", "Z");
    PP("#ifdef UNDEF\n#error should not fire\n#endif\nok", "ok");
    ctx_destroy(ctx);
}

TEST(cpp_directive, conditional_errors)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#endif\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    pp_text(ctx, "#if 1\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 2);
    pp_text(ctx, "#else\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 3);
    pp_text(ctx, "#if 1\n#else\n#elif 1\n#endif\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 4);
    pp_text(ctx, "#if 1\n#else\n#else\n#endif\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 5);
    ctx_destroy(ctx);
}

TEST(cpp_directive, null_and_unknown_directives)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#\nx", "x");
    PP("#   \nx", "x");
    pp_text(ctx, "#foo\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(cpp_directive, comments_in_directives)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("# /* c */ define /* c */ A /* c */ 1 /* c */\nA", "1");
    PP("#if 1 /* c */\nT\n#endif", "T");
    PP("#define F(x) /* c */ x\nF(1)", "1");
    ctx_destroy(ctx);
}

TEST(cpp_directive, line_directive)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("__LINE__\n#line 100\n__LINE__", "1 100");
    PP("#line 50 \"foo.c\"\n__LINE__ __FILE__", "50 \"foo.c\"");
    PP("#line 7\n__LINE__\n__LINE__", "7 8");
    ctx_destroy(ctx);
}

TEST(cpp_directive, predefined_macros)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("__STDC__", "1");
    PP("__STDC_VERSION__", "199901L");
    PP("__STDC_HOSTED__", "1");
    PP("__STDC_NO_COMPLEX__", "1");
    PP("__FILE__", "\"t.c\"");
    PP("__LINE__", "1");
    PP("\n\n__LINE__", "3");
    PP("__CHAR_BIT__", "8");
    PP("__x86_64__ __LP64__", "1 1");
    PP("#if defined(__APPLE__)\nT\n#endif", "T");
    PP("#if __STDC_VERSION__ >= 199901L\nT\n#endif", "T");
    ctx_destroy(ctx);
}

TEST(cpp_directive, error_directive)
{
    Cap c;
    cap_init(&c);
    pp_text(c.ctx, "#error something is wrong\n", NULL);
    char *out = cap_finish(&c, c.ctx->arena);
    CHECK(strstr(out, "error: #error something is wrong") != NULL);
    CHECK_EQ(c.ctx->diag.n_errors, 1);
    ctx_destroy(c.ctx);
}

TEST(cpp_directive, warning_directive)
{
    Cap c;
    cap_init(&c);
    pp_text(c.ctx, "#warning careful\nx\n", NULL);
    char *out = cap_finish(&c, c.ctx->arena);
    CHECK(strstr(out, "warning: #warning careful") != NULL);
    CHECK_EQ(c.ctx->diag.n_warnings, 1);
    CHECK_EQ(c.ctx->diag.n_errors, 0);
    ctx_destroy(c.ctx);
}

TEST(cpp_directive, pragma)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#pragma GCC diagnostic push\nx", "x");
    PP("#pragma STDC FP_CONTRACT ON\ny", "y");
    PP("_Pragma(\"once\")\nz", "z");
    PP("_Pragma(\"GCC diagnostic ignored \\\"-Wall\\\"\")\nw", "w");
    ctx_destroy(ctx);
}

TEST(cpp_directive, no_newline_at_end_of_file)
{
    Cap c;
    cap_init(&c);
    c.ctx->diag.wall = true;
    pp_text(c.ctx, "x", NULL);
    char *out = cap_finish(&c, c.ctx->arena);
    CHECK(strstr(out, "no newline at end of file") != NULL);
    ctx_destroy(c.ctx);
}

TEST(cpp_directive, include_quote_and_angle)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h1 = test_path_join(a, dir, "one.h");
    char *h2 = test_path_join(a, dir, "two.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h1, "ONE"));
    REQUIRE(test_write_text(h2, "TWO"));
    REQUIRE(test_write_text(main_path, "#include \"one.h\"\n#include <two.h>\n"));

    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, (const char *[]){ dir, NULL });
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "ONE TWO");
    CHECK_EQ(ctx->diag.n_errors, 0);
    ctx_destroy(ctx);
}

TEST(cpp_directive, include_search_order)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *sub = test_path_join(a, dir, "sub");
    REQUIRE(test_mkdir(sub));
    char *main_path = test_path_join(a, dir, "main.c");
    char *near = test_path_join(a, dir, "x.h");
    char *far = test_path_join(a, sub, "x.h");
    char *only_far = test_path_join(a, sub, "y.h");
    REQUIRE(test_write_text(near, "NEAR"));
    REQUIRE(test_write_text(far, "FAR"));
    REQUIRE(test_write_text(only_far, "ONLYFAR"));
    /* main.c is in dir, so "x.h" resolves next to it; "y.h" only exists in
       the -I directory. */
    REQUIRE(test_write_text(main_path, "#include \"x.h\"\n#include \"y.h\"\n"));
    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, (const char *[]){ sub, NULL });
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "NEAR ONLYFAR");
    ctx_destroy(ctx);
}

TEST(cpp_directive, include_not_found)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#include <no_such_header.h>\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    pp_text(ctx, "#include \"no_such_header.h\"\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 2);
    ctx_destroy(ctx);
}

TEST(cpp_directive, include_with_macro_operand)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h = test_path_join(a, dir, "hdr.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h, "INCLUDED"));
    REQUIRE(test_write_text(main_path,
                            "#define HDR <hdr.h>\n#define Q \"hdr.h\"\n"
                            "#include HDR\n#include Q\n"));
    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, (const char *[]){ dir, NULL });
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "INCLUDED INCLUDED");
    ctx_destroy(ctx);
}

TEST(cpp_directive, pragma_once)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h = test_path_join(a, dir, "once.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h, "#pragma once\nX\n"));
    REQUIRE(test_write_text(main_path, "#include \"once.h\"\n#include \"once.h\"\n"));
    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, NULL);
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "X");
    ctx_destroy(ctx);
}

TEST(cpp_directive, include_guards)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h = test_path_join(a, dir, "g.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h, "#ifndef G_H\n#define G_H\nX\n#endif\n"));
    REQUIRE(test_write_text(main_path, "#include \"g.h\"\n#include \"g.h\"\n"));
    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, NULL);
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "X");
    ctx_destroy(ctx);
}

TEST(cpp_directive, nested_includes)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *inner = test_path_join(a, dir, "inner.h");
    char *outer = test_path_join(a, dir, "outer.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(inner, "INNER"));
    REQUIRE(test_write_text(outer, "#include \"inner.h\"\nOUTER\n"));
    REQUIRE(test_write_text(main_path, "#include \"outer.h\"\nMAIN\n"));
    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, NULL);
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "INNER OUTER MAIN");
    ctx_destroy(ctx);
}

TEST(cpp_directive, include_cycle_is_bounded)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h = test_path_join(a, dir, "loop.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h, "#include \"loop.h\"\n"));
    REQUIRE(test_write_text(main_path, "#include \"loop.h\"\n"));
    size_t n = 0;
    pp_file_setup(ctx, main_path, &n, NULL, NULL);
    CHECK(ctx->diag.n_errors >= 1);
    ctx_destroy(ctx);
}

TEST(cpp_directive, invocation_does_not_cross_an_include)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h = test_path_join(a, dir, "empty.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h, ""));
    REQUIRE(test_write_text(main_path, "#define F(x) [x]\nF\n#include \"empty.h\"\n(1)\n"));
    size_t n = 0;
    Token *toks = pp_file_setup(ctx, main_path, &n, NULL, NULL);
    REQUIRE(toks != NULL);
    CHECK_STR_EQ(tokens_text(a, toks, n), "F ( 1 )");
    ctx_destroy(ctx);
}

TEST(cpp_directive, include_records_dependencies)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *h = test_path_join(a, dir, "dep.h");
    char *main_path = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(h, "X"));
    REQUIRE(test_write_text(main_path, "#include \"dep.h\"\n"));

    uint32_t id = 0;
    REQUIRE(src_add_file(&ctx->src, main_path, main_path, &id, &ctx->diag));
    CppOptions co;
    memset(&co, 0, sizeof co);
    vec_init(&co.defines, a, sizeof(const char *));
    vec_init(&co.undefs, a, sizeof(const char *));
    vec_init(&co.pre_includes, a, sizeof(const char *));
    vec_init(&co.include_dirs, a, sizeof(IncludeDir));
    Cpp *cpp = cpp_create(ctx, &co);
    size_t n = 0;
    cpp_run(cpp, id, &n);
    const Vec *files = cpp_included_files(cpp);
    REQUIRE(vec_len(files) == 1);
    CHECK_STR_EQ(vec_get(files, const char *, 0), h);
    ctx_destroy(ctx);
}

void register_cpp_directive_tests(TestRegistry *r)
{
    TEST_ADD(r, cpp_directive, ifdef_ifndef_else);
    TEST_ADD(r, cpp_directive, elif_chain);
    TEST_ADD(r, cpp_directive, skipped_groups_are_not_processed);
    TEST_ADD(r, cpp_directive, conditional_errors);
    TEST_ADD(r, cpp_directive, null_and_unknown_directives);
    TEST_ADD(r, cpp_directive, comments_in_directives);
    TEST_ADD(r, cpp_directive, line_directive);
    TEST_ADD(r, cpp_directive, predefined_macros);
    TEST_ADD(r, cpp_directive, error_directive);
    TEST_ADD(r, cpp_directive, warning_directive);
    TEST_ADD(r, cpp_directive, pragma);
    TEST_ADD(r, cpp_directive, no_newline_at_end_of_file);
    TEST_ADD(r, cpp_directive, include_quote_and_angle);
    TEST_ADD(r, cpp_directive, include_search_order);
    TEST_ADD(r, cpp_directive, include_not_found);
    TEST_ADD(r, cpp_directive, include_with_macro_operand);
    TEST_ADD(r, cpp_directive, pragma_once);
    TEST_ADD(r, cpp_directive, include_guards);
    TEST_ADD(r, cpp_directive, nested_includes);
    TEST_ADD(r, cpp_directive, include_cycle_is_bounded);
    TEST_ADD(r, cpp_directive, invocation_does_not_cross_an_include);
    TEST_ADD(r, cpp_directive, include_records_dependencies);
}
