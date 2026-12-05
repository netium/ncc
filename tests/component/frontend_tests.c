/* Component tests for the parser and semantic analysis: the front end
   through ncc -fsyntax-only, -dump-ast and -dump-tokens. */
#include "testlib/test.h"
#include "testlib/helpers.h"
#include "testlib/testutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const fixtures[] = { "decls", "exprs", "stmts", "inits", "types", NULL };

static char *rel_fixture(Arena *a, const char *name)
{
    return arena_printf(a, "tests/component/fixtures/frontend/%s.c", name);
}

static char *rel_expected(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/component/expected/frontend/%s%s", name, ext);
}

static void run_ncc(Arena *a, ProcResult *res, const char *const *args)
{
    Vec v;
    vec_init(&v, a, sizeof(char *));
    vec_push_val(&v, char *, (char *)test_ncc_bin());
    for (size_t i = 0; args[i]; i++)
        vec_push_val(&v, char *, (char *)args[i]);
    vec_push_val(&v, char *, NULL);
    if (!proc_run(a, vec_data(&v, char *), NULL, 30000, res))
        test_fail(__FILE__, __LINE__, "cannot run %s", test_ncc_bin());
}

/* Every fixture must pass -fsyntax-only with warnings as errors. */
TEST(frontend, fixtures_are_valid)
{
    Arena *a = arena_create(0);
    for (size_t i = 0; fixtures[i]; i++) {
        char *src = test_src_path(a, rel_fixture(a, fixtures[i]));
        ProcResult r;
        const char *args[] = { "-fsyntax-only", "-Wall", "-Werror", src, NULL };
        run_ncc(a, &r, args);
        if (r.exit_code != 0 || r.err_len != 0)
            test_fail(__FILE__, __LINE__, "fixture %s rejected:\n%s", fixtures[i], r.err);
        CHECK_STR_EQ(r.out, "");
    }
    arena_destroy(a);
}

/* The AST dump of each fixture matches its golden file. */
TEST(frontend, ast_dump_matches_golden)
{
    Arena *a = arena_create(0);
    for (size_t i = 0; fixtures[i]; i++) {
        char *src = test_src_path(a, rel_fixture(a, fixtures[i]));
        ProcResult r;
        const char *args[] = { "-dump-ast", src, NULL };
        run_ncc(a, &r, args);
        CHECK_EQ(r.exit_code, 0);
        char *golden = test_src_path(a, rel_expected(a, fixtures[i], ".ast"));
        test_golden(a, golden, r.out, r.out_len);
    }
    arena_destroy(a);
}

TEST(frontend, dump_tokens_shows_converted_stream)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "#define N 3\nint x = N;\n"));

    ProcResult r;
    const char *args[] = { "-dump-tokens", src, NULL };
    run_ncc(a, &r, args);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "identifier 'int' keyword int") != NULL);
    CHECK(strstr(r.out, "number '3' (macro)") != NULL);
    CHECK(strstr(r.out, "punctuator '='") != NULL);
    arena_destroy(a);
}

TEST(frontend, diagnostics_have_locations)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);

    struct {
        const char *src;
        const char *fragment;
        bool        is_error;
    } cases[] = {
        { "int f(void) { return undeclared; }\n", "error: use of undeclared identifier 'undeclared'" , true },
        { "int f(void) { return nosuch(1); }\n", "error: implicit declaration of function 'nosuch'" , true },
        { "int g(int); int f(void) { return g(1, 2); }\n", "error: function takes 1 argument(s) but 2 were provided" , true },
        { "int f(void) { 1 = 2; }\n", "error: expression is not assignable" , true },
        { "const int c = 1; int f(void) { c = 2; }\n", "error: cannot assign to a const-qualified expression" , true },
        { "int f(void) { int *p; int i; p = i; }\n", "error: conversion between pointer and integer without a cast" , true },
        { "int f(void) { int *p; double d; p = d; }\n", "error: incompatible types 'int *' and 'double'" , true },
        { "struct S { int a; }; int f(struct S s) { return s.b; }\n", "error: no member named 'b' in 'struct S'" , true },
        { "int f(void) { return 1 }\n", "error: expected ';'" , true },
        { "int f(void) { }\n", "warning: control reaches end of non-void function", false },
        { "int f(void) { int unused; return 0; }\n", "warning: unused variable 'unused'", false },
        { "int f(void) { switch (1) { case 1: ; case 1: ; } }\n", "error: duplicate case value" , true },
        { "int x = 1 / 0;\n", "error: division by zero in constant expression" , true },
        { "int x = 2147483647 + 1;\n", "error: overflow in constant expression" , true },
        { "int f(int n) { int a[n]; goto in; in: ; }\n", "", false },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char *src = test_path_join(a, dir, "bad.c");
        REQUIRE(test_write_text(src, cases[i].src));
        ProcResult r;
        const char *args[] = { "-fsyntax-only", "-Wall", src, NULL };
        run_ncc(a, &r, args);
        CHECK_EQ(r.exit_code, cases[i].is_error ? 1 : 0);
        if (strstr(r.err, cases[i].fragment) == NULL)
            test_fail(__FILE__, __LINE__, "case %zu: stderr lacks '%s':\n%s", i,
                      cases[i].fragment, r.err);
    }
    arena_destroy(a);
}

TEST(frontend, warning_controls)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "int f(void) { int unused; return 0; }\n"));

    ProcResult r;
    const char *args1[] = { "-fsyntax-only", src, NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.err, "");

    const char *args2[] = { "-fsyntax-only", "-Wall", src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.err, "unused variable") != NULL);

    const char *args3[] = { "-fsyntax-only", "-Wall", "-w", src, NULL };
    run_ncc(a, &r, args3);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.err, "");

    const char *args4[] = { "-fsyntax-only", "-Wall", "-Werror", src, NULL };
    run_ncc(a, &r, args4);
    CHECK_EQ(r.exit_code, 1);
    CHECK(strstr(r.err, "error: unused variable") != NULL);
    arena_destroy(a);
}

TEST(frontend, error_limit)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    /* Twenty separate undeclared identifiers. */
    StrBuf sb;
    sb_init(&sb, a);
    sb_puts(&sb, "int f(void) {\n");
    for (int i = 0; i < 20; i++)
        sb_printf(&sb, "  undeclared%d;\n", i);
    sb_puts(&sb, "  return 0;\n}\n");
    REQUIRE(test_write_text(src, sb_str(&sb)));

    ProcResult r;
    const char *args1[] = { "-fsyntax-only", "-ferror-limit=3", src, NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 1);
    CHECK(strstr(r.err, "too many errors emitted") != NULL);
    int count = 0;
    for (const char *q = r.err; (q = strstr(q, ": error: ")) != NULL; q += 8)
        count++;
    CHECK_EQ(count, 3);

    const char *args2[] = { "-fsyntax-only", src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 1);
    count = 0;
    for (const char *q = r.err; (q = strstr(q, ": error: ")) != NULL; q += 8)
        count++;
    CHECK_EQ(count, 20);
    arena_destroy(a);
}

TEST(frontend, bundled_headers_parse)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src,
                            "#include <stdarg.h>\n"
                            "#include <stddef.h>\n"
                            "#include <stdbool.h>\n"
                            "#include <stdint.h>\n"
                            "#include <limits.h>\n"
                            "#include <float.h>\n"
                            "#include <iso646.h>\n"
                            "#include <inttypes.h>\n"
                            "int sum(int n, ...)\n"
                            "{\n"
                            "    va_list ap;\n"
                            "    int total = 0;\n"
                            "    va_start(ap, n);\n"
                            "    for (int i = 0; i < n; i++)\n"
                            "        total += va_arg(ap, int);\n"
                            "    va_end(ap);\n"
                            "    return total;\n"
                            "}\n"
                            "size_t sizes(void) { return sizeof(size_t) + sizeof(int64_t); }\n"
                            "bool flag = true;\n"
                            "int big = INT_MAX;\n"
                            "double eps = DBL_EPSILON;\n"
                            "int fmt(void) { return (int)sizeof(PRId64); }\n"));

    ProcResult r;
    const char *args[] = { "-fsyntax-only", "-Wall", "-Werror", src, NULL };
    run_ncc(a, &r, args);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "bundled headers rejected:\n%s", r.err);
    arena_destroy(a);
}

TEST(frontend, no_crash_on_malformed_input)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    static const char *const inputs[] = {
        "",
        "int",
        "int f(",
        "int f(void) {",
        "}}}}",
        "struct {",
        "enum {",
        "int a[",
        "int f(void) { return (1 + ; }",
        "#define",
        "#if",
        "typedef",
        "int x = \"unterminated",
        "int x = 'a",
        "/* unterminated comment",
        "int f(void) { int x = 1; x = x + ; }",
        "\x01\x02\x03",
        "int f(void) { switch (1) { case: ; } }",
        "int a[1][2][3][4][5][6][7][8][9][10][11][12];",
        "int f(void) { return f(f(f(f(f(f(f(f(f(f(1)))))))))); }",
    };
    for (size_t i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
        char *src = test_path_join(a, dir, "bad.c");
        REQUIRE(test_write_text(src, inputs[i]));
        ProcResult r;
        const char *args[] = { "-fsyntax-only", src, NULL };
        run_ncc(a, &r, args);
        CHECK_EQ(r.term_signal, 0);
        CHECK(!r.timed_out);
        if (r.exit_code != 0 && r.exit_code != 1 && r.exit_code != 2)
            test_fail(__FILE__, __LINE__, "input %zu: unexpected exit code %d", i, r.exit_code);
    }
    arena_destroy(a);
}

void register_frontend_component_tests(TestRegistry *r)
{
    TEST_ADD(r, frontend, fixtures_are_valid);
    TEST_ADD(r, frontend, ast_dump_matches_golden);
    TEST_ADD(r, frontend, dump_tokens_shows_converted_stream);
    TEST_ADD(r, frontend, diagnostics_have_locations);
    TEST_ADD(r, frontend, warning_controls);
    TEST_ADD(r, frontend, error_limit);
    TEST_ADD(r, frontend, bundled_headers_parse);
    TEST_ADD(r, frontend, no_crash_on_malformed_input);
}
