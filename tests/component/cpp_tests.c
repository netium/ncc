/* Component tests for the preprocessor: the stage API on fixture files and
   the ncc binary restricted to -E. */
#include "testlib/test.h"
#include "testlib/helpers.h"
#include "testlib/testutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpp/cpp.h"
#include "ctx.h"
#include "lex/lexer.h"
#include "util/strbuf.h"

static const char *const fixture_names[] = { "basic", "nested", "macros", "strings",
                                             "headers", NULL };

static char *rel_fixture(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/component/fixtures/cpp/%s%s", name, ext);
}

static char *rel_expected(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/component/expected/cpp/%s%s", name, ext);
}

/* Preprocesses a fixture and returns a stable dump of the token stream. */
static char *dump_fixture(CompilerContext *ctx, const char *rel,
                          const char *const *defines)
{
    char *abs = test_src_path(ctx->arena, rel);
    uint32_t id = 0;
    if (!src_add_file(&ctx->src, abs, rel, &id, &ctx->diag))
        return NULL;
    CppOptions co;
    memset(&co, 0, sizeof co);
    co.trigraphs = true;
    co.sys_include_dir = test_include_dir();
    vec_init(&co.defines, ctx->arena, sizeof(const char *));
    vec_init(&co.undefs, ctx->arena, sizeof(const char *));
    vec_init(&co.pre_includes, ctx->arena, sizeof(const char *));
    vec_init(&co.include_dirs, ctx->arena, sizeof(IncludeDir));
    Cpp *cpp = cpp_create(ctx, &co);
    cpp_add_predefined(cpp);
    if (defines)
        for (size_t i = 0; defines[i]; i++)
            cpp_add_define(cpp, defines[i]);
    size_t n = 0;
    Token *toks = cpp_run(cpp, id, &n);

    StrBuf sb;
    sb_init(&sb, ctx->arena);
    for (size_t i = 0; i < n; i++) {
        const Token *t = &toks[i];
        if (t->kind == TK_EOF)
            break;
        const char *file;
        unsigned line, col;
        src_locate(&ctx->src, (t->flags & TF_MACRO) ? t->exp_loc : t->loc, &file, &line,
                   &col);
        sb_printf(&sb, "%s:%u:%u %s", file ? file : "?", line, col,
                  token_kind_str(t->kind));
        if (t->kind == TK_PUNCT)
            sb_printf(&sb, " '%s'", punct_str((Punct)t->id));
        else if (t->kind == TK_IDENT && t->id != 0)
            sb_printf(&sb, " keyword %s", keyword_str((Keyword)t->id));
        else
            sb_printf(&sb, " '%.*s'", (int)t->len, t->text);
        if (t->flags & TF_MACRO)
            sb_puts(&sb, " macro");
        sb_putc(&sb, '\n');
    }
    return sb_take(&sb);
}

static void run_ncc_cwd(Arena *a, ProcResult *res, const char *cwd,
                        const char *const *args)
{
    Vec v;
    vec_init(&v, a, sizeof(char *));
    vec_push_val(&v, char *, (char *)test_ncc_bin());
    for (size_t i = 0; args[i]; i++)
        vec_push_val(&v, char *, (char *)args[i]);
    vec_push_val(&v, char *, NULL);
    if (!proc_run(a, vec_data(&v, char *), cwd, 30000, res))
        test_fail(__FILE__, __LINE__, "cannot run %s", test_ncc_bin());
}

static void run_ncc(Arena *a, ProcResult *res, const char *const *args)
{
    run_ncc_cwd(a, res, NULL, args);
}

static char *fixture_abs(Arena *a, const char *name)
{
    return test_src_path(a, rel_fixture(a, name, ".c"));
}

TEST(cpp_component, token_dumps_match_golden)
{
    CompilerContext *ctx = ctx_create(NULL);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *rel = rel_fixture(ctx->arena, fixture_names[i], ".c");
        char *dump = dump_fixture(ctx, rel, NULL);
        REQUIRE(dump != NULL);
        CHECK_EQ(ctx->diag.n_errors, 0);
        char *golden = test_src_path(ctx->arena, rel_expected(ctx->arena, fixture_names[i],
                                                              ".tokens"));
        test_golden(ctx->arena, golden, dump, strlen(dump));
    }
    ctx_destroy(ctx);
}

TEST(cpp_component, preprocess_output_matches_golden)
{
    Arena *a = arena_create(0);
    for (size_t i = 0; fixture_names[i]; i++) {
        /* Run from the source root with a relative path so that the line
           markers in the golden files do not contain absolute paths. */
        char *src = rel_fixture(a, fixture_names[i], ".c");
        ProcResult r;
        const char *args1[] = { "-E", src, NULL };
        run_ncc_cwd(a, &r, test_src_root(), args1);
        CHECK_EQ(r.exit_code, 0);
        CHECK_STR_EQ(r.err, "");
        char *g1 = test_src_path(a, rel_expected(a, fixture_names[i], ".E"));
        test_golden(a, g1, r.out, r.out_len);

        const char *args2[] = { "-E", "-P", src, NULL };
        run_ncc_cwd(a, &r, test_src_root(), args2);
        CHECK_EQ(r.exit_code, 0);
        char *g2 = test_src_path(a, rel_expected(a, fixture_names[i], ".EP"));
        test_golden(a, g2, r.out, r.out_len);
    }
    arena_destroy(a);
}

/* The fixtures that do not include system headers must preprocess to the
   same token sequence as the system compiler. */
TEST(cpp_component, differential_against_cc)
{
    static const char *const plain[] = { "basic", "nested", "macros", "strings", NULL };
    Arena *a = arena_create(0);
    CompilerContext *ctx = ctx_create(NULL);
    for (size_t i = 0; plain[i]; i++) {
        char *src = fixture_abs(a, plain[i]);
        ProcResult mine, theirs;
        const char *args1[] = { "-E", "-P", src, NULL };
        run_ncc(a, &mine, args1);
        REQUIRE(proc_run(a, (char *const[]){ (char *)"cc", (char *)"-E", (char *)"-P",
                                             (char *)"-std=c99", src, NULL },
                         NULL, 30000, &theirs));
        if (theirs.exit_code != 0) {
            SKIP("cc cannot preprocess the fixture");
        }
        Lexed lm, lt;
        lex_text(ctx, &lm, mine.out);
        lex_text(ctx, &lt, theirs.out);
        char *sm = tokens_text(ctx->arena, lm.toks, lm.n);
        char *st = tokens_text(ctx->arena, lt.toks, lt.n);
        if (strcmp(sm, st) != 0)
            test_fail(__FILE__, __LINE__, "fixture %s differs from cc\n  ncc: %s\n  cc:  %s",
                      plain[i], sm, st);
    }
    ctx_destroy(ctx);
    arena_destroy(a);
}

TEST(cpp_component, define_and_undef_options)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "int x = FOO;\nint y = BAR;\n"));

    ProcResult r;
    const char *args1[] = { "-E", "-P", "-DFOO=42", "-DBAR", src, NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "int x = 42;\nint y = 1;\n");

    const char *args2[] = { "-E", "-P", "-DFOO=42", "-UFOO", src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "int x = FOO;\nint y = BAR;\n");

    const char *args3[] = { "-E", "-P", "-DF(x)=((x)+1)", src, NULL };
    run_ncc(a, &r, args3);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "int x = FOO;\nint y = BAR;\n");

    REQUIRE(test_write_text(src, "int x = F(1);\n"));
    const char *args4[] = { "-E", "-P", "-DF(x)=((x)+1)", src, NULL };
    run_ncc(a, &r, args4);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "int x = ((1)+1);\n");
    arena_destroy(a);
}

TEST(cpp_component, include_options)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *inc = test_path_join(a, dir, "inc");
    REQUIRE(test_mkdir(inc));
    char *hdr = test_path_join(a, inc, "hdr.h");
    char *pre = test_path_join(a, inc, "pre.h");
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(hdr, "from_header\n"));
    REQUIRE(test_write_text(pre, "from_preinclude\n"));
    REQUIRE(test_write_text(src, "#include <hdr.h>\nmain\n"));

    ProcResult r;
    const char *args1[] = { "-E", "-P", "-I", inc, src, NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "from_header\nmain\n");

    const char *args2[] = { "-E", "-P", "-I", inc, "-include", pre, src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "from_preinclude\nfrom_header\nmain\n");

    /* Without -I the header is not found. */
    const char *args3[] = { "-E", "-P", src, NULL };
    run_ncc(a, &r, args3);
    CHECK_EQ(r.exit_code, 1);
    CHECK(strstr(r.err, "file 'hdr.h' not found") != NULL);
    arena_destroy(a);
}

TEST(cpp_component, nostdinc)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "#include <stdbool.h>\nbool b = true;\n"));

    ProcResult r;
    const char *args1[] = { "-E", "-P", src, NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "_Bool b = 1;\n");

    const char *args2[] = { "-E", "-P", "-nostdinc", src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 1);
    CHECK(strstr(r.err, "file 'stdbool.h' not found") != NULL);
    arena_destroy(a);
}

TEST(cpp_component, line_markers_and_comments)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "/* a comment */\nint x;\n\nint y;\n"));

    ProcResult r;
    const char *args1[] = { "-E", src, NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "# 1 \"") != NULL);
    CHECK(strstr(r.out, "a comment") == NULL);

    const char *args2[] = { "-E", "-P", src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "# 1 \"") == NULL);
    CHECK_STR_EQ(r.out, "int x;\nint y;\n");

    const char *args3[] = { "-E", "-P", "-C", src, NULL };
    run_ncc(a, &r, args3);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "/* a comment */") != NULL);
    arena_destroy(a);
}

TEST(cpp_component, dump_macros)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "#define LOCAL 1\nint x;\n"));

    ProcResult r;
    const char *args[] = { "-E", "-dM", src, NULL };
    run_ncc(a, &r, args);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "#define __STDC__ 1\n") != NULL);
    CHECK(strstr(r.out, "#define __STDC_VERSION__ 199901L\n") != NULL);
    CHECK(strstr(r.out, "#define __STDC_NO_COMPLEX__ 1\n") != NULL);
    CHECK(strstr(r.out, "#define __x86_64__ 1\n") != NULL);
    CHECK(strstr(r.out, "#define LOCAL 1\n") != NULL);
    CHECK(strstr(r.out, "int x;") == NULL);
    arena_destroy(a);
}

TEST(cpp_component, dump_tokens)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "#define K 7\nint x = K;\n"));

    ProcResult r;
    const char *args[] = { "-E", "-dump-tokens", src, NULL };
    run_ncc(a, &r, args);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "identifier 'int'") != NULL);
    CHECK(strstr(r.out, "number '7' (macro)") != NULL);
    CHECK(strstr(r.out, "punctuator '='") != NULL);
    arena_destroy(a);
}

TEST(cpp_component, diagnostics)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);

    struct {
        const char *text;
        const char *fragment;
    } cases[] = {
        { "#foo\n", "invalid preprocessing directive #foo" },
        { "#if 1\n", "unterminated conditional directive" },
        { "#endif\n", "#endif without #if" },
        { "#include <nope.h>\n", "file 'nope.h' not found" },
        { "#error boom\n", "error: #error boom" },
        { "#define F(a) a\nF(1,2)\n", "too many arguments" },
        { "#define A ##\n", "## cannot appear at either end" },
        { "#if 1 / 0\n#endif\n", "division by zero in preprocessor expression" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char *src = test_path_join(a, dir, "bad.c");
        REQUIRE(test_write_text(src, cases[i].text));
        ProcResult r;
        const char *args[] = { "-E", src, NULL };
        run_ncc(a, &r, args);
        CHECK_EQ(r.exit_code, 1);
        CHECK_EQ(r.term_signal, 0);
        if (strstr(r.err, cases[i].fragment) == NULL)
            test_fail(__FILE__, __LINE__, "case %zu: stderr lacks '%s':\n%s", i,
                      cases[i].fragment, r.err);
    }
    arena_destroy(a);
}

TEST(cpp_component, usage_errors)
{
    Arena *a = arena_create(0);
    ProcResult r;

    const char *args1[] = { NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 2);
    CHECK(strstr(r.err, "no input files") != NULL);

    const char *args2[] = { "-zzz", "x.c", NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 2);
    CHECK(strstr(r.err, "unknown option '-zzz'") != NULL);

    const char *args3[] = { "-I", NULL };
    run_ncc(a, &r, args3);
    CHECK_EQ(r.exit_code, 2);
    CHECK(strstr(r.err, "requires an argument") != NULL);

    const char *args4[] = { "-std=c11", "x.c", NULL };
    run_ncc(a, &r, args4);
    CHECK_EQ(r.exit_code, 2);
    CHECK(strstr(r.err, "unsupported language standard 'c11'") != NULL);

    const char *args5[] = { "no_such_file.c", NULL };
    run_ncc(a, &r, args5);
    CHECK_EQ(r.exit_code, 2);
    CHECK(strstr(r.err, "cannot open 'no_such_file.c'") != NULL);
    arena_destroy(a);
}

TEST(cpp_component, help_and_version)
{
    Arena *a = arena_create(0);
    ProcResult r;
    const char *args1[] = { "--help", NULL };
    run_ncc(a, &r, args1);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "usage: ncc [options] file...") != NULL);
    CHECK(strstr(r.out, "-fsyntax-only") != NULL);

    const char *args2[] = { "--version", NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "ncc ") == r.out);
    arena_destroy(a);
}

TEST(cpp_component, stdin)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *in = test_path_join(a, dir, "in.c");
    REQUIRE(test_write_text(in, "#define N 3\nN\n"));
    /* The driver reads standard input only through the "-" file name, which
       proc_run cannot redirect, so feed the file through a shell. */
    char *cmd = arena_printf(a, "\"%s\" -E -P - < \"%s\"", test_ncc_bin(), in);
    ProcResult r;
    REQUIRE(proc_run(a, (char *const[]){ (char *)"/bin/sh", (char *)"-c", cmd, NULL },
                     NULL, 30000, &r));
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "3\n");
    arena_destroy(a);
}

void register_cpp_component_tests(TestRegistry *r)
{
    TEST_ADD(r, cpp_component, token_dumps_match_golden);
    TEST_ADD(r, cpp_component, preprocess_output_matches_golden);
    TEST_ADD(r, cpp_component, differential_against_cc);
    TEST_ADD(r, cpp_component, define_and_undef_options);
    TEST_ADD(r, cpp_component, include_options);
    TEST_ADD(r, cpp_component, nostdinc);
    TEST_ADD(r, cpp_component, line_markers_and_comments);
    TEST_ADD(r, cpp_component, dump_macros);
    TEST_ADD(r, cpp_component, dump_tokens);
    TEST_ADD(r, cpp_component, diagnostics);
    TEST_ADD(r, cpp_component, usage_errors);
    TEST_ADD(r, cpp_component, help_and_version);
    TEST_ADD(r, cpp_component, stdin);
}
