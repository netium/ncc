/* System tests: the compiler as a program. Sources under tests/system/cases
   are compiled, linked and run; their output is compared with the expected
   files and with the output of the system compiler. */
#include "testlib/test.h"
#include "testlib/helpers.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util/arena.h"
#include "util/vec.h"

/* The cases whose standard output is compared with a golden file. */
static const char *const cases[] = { "hello", "arith", "structs", "floats", "control",
                                     "pointers", "variadic", "library", "initializers", "vla",
                                     NULL };

static char *rel_case(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/system/cases/%s%s", name, ext);
}

static char *rel_expected(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/system/expected/%s%s", name, ext);
}

static void run_argv(Arena *a, ProcResult *res, const char *const *args, const char *cwd)
{
    Vec v;
    vec_init(&v, a, sizeof(char *));
    for (size_t i = 0; args[i]; i++)
        vec_push_val(&v, char *, (char *)args[i]);
    vec_push_val(&v, char *, NULL);
    if (!proc_run(a, vec_data(&v, char *), cwd, 60000, res))
        test_fail(__FILE__, __LINE__, "cannot run %s", args[0]);
}

static void run_ncc(Arena *a, ProcResult *res, const char *const *args)
{
    Vec v;
    vec_init(&v, a, sizeof(char *));
    vec_push_val(&v, char *, (char *)test_ncc_bin());
    for (size_t i = 0; args[i]; i++)
        vec_push_val(&v, char *, (char *)args[i]);
    vec_push_val(&v, char *, NULL);
    if (!proc_run(a, vec_data(&v, char *), test_src_root(), 60000, res))
        test_fail(__FILE__, __LINE__, "cannot run %s", test_ncc_bin());
}

/* Compiles a case with ncc and returns the path of the executable. */
static char *build_case(Arena *a, const char *dir, const char *name)
{
    char *src = rel_case(a, name, ".c");
    char *exe = test_path_join(a, dir, name);
    const char *args[] = { src, "-o", exe, NULL };
    ProcResult r;
    run_ncc(a, &r, args);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "ncc failed for %s:\n%s", src, r.err);
    return exe;
}

/* Every case compiles, links and produces its expected output. */
TEST(system, cases_produce_expected_output)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; cases[i]; i++) {
        char *exe = build_case(a, dir, cases[i]);
        const char *run[] = { exe, NULL };
        ProcResult r;
        run_argv(a, &r, run, dir);
        if (r.exit_code != 0)
            test_fail(__FILE__, __LINE__, "%s exited with %d:\n%s", cases[i], r.exit_code,
                      r.err);
        char *golden = test_src_path(a, rel_expected(a, cases[i], ".out"));
        test_golden(a, golden, r.out, r.out_len);
    }
    arena_destroy(a);
}

/* The system compiler produces the same output for every case. */
TEST(system, cases_agree_with_the_system_compiler)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; cases[i]; i++) {
        char *src = test_src_path(a, rel_case(a, cases[i], ".c"));
        char *exe = test_path_join(a, dir, "cc_out");
        const char *args[] = { "cc", "-std=c99", "-arch", "x86_64", src, "-o", exe, NULL };
        ProcResult cr;
        run_argv(a, &cr, args, test_src_root());
        if (cr.exit_code != 0) {
            test_skip("the system compiler cannot build the case");
            arena_destroy(a);
            return;
        }
        const char *run[] = { exe, NULL };
        ProcResult theirs;
        run_argv(a, &theirs, run, dir);

        char *mine_exe = build_case(a, dir, cases[i]);
        const char *run2[] = { mine_exe, NULL };
        ProcResult mine;
        run_argv(a, &mine, run2, dir);
        if (mine.out_len != theirs.out_len ||
            memcmp(mine.out, theirs.out, mine.out_len) != 0)
            test_fail(__FILE__, __LINE__, "%s differs from the system compiler:\n--- ncc\n%s\n"
                      "--- cc\n%s", cases[i], mine.out, theirs.out);
    }
    arena_destroy(a);
}

/* Optimisation must not change what a program prints. */
TEST(system, optimisation_preserves_the_output)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; cases[i]; i++) {
        char *src = rel_case(a, cases[i], ".c");
        char *exe0 = test_path_join(a, dir, "o0");
        char *exe1 = test_path_join(a, dir, "o1");
        const char *a0[] = { src, "-o", exe0, NULL };
        const char *a1[] = { "-O1", src, "-o", exe1, NULL };
        ProcResult r;
        run_ncc(a, &r, a0);
        if (r.exit_code != 0)
            test_fail(__FILE__, __LINE__, "ncc failed for %s:\n%s", src, r.err);
        run_ncc(a, &r, a1);
        if (r.exit_code != 0)
            test_fail(__FILE__, __LINE__, "ncc -O1 failed for %s:\n%s", src, r.err);

        const char *run0[] = { exe0, NULL };
        const char *run1[] = { exe1, NULL };
        ProcResult r0, r1;
        run_argv(a, &r0, run0, dir);
        run_argv(a, &r1, run1, dir);
        CHECK_EQ(r0.exit_code, r1.exit_code);
        if (r0.out_len != r1.out_len || memcmp(r0.out, r1.out, r0.out_len) != 0)
            test_fail(__FILE__, __LINE__, "%s differs between -O0 and -O1:\n--- -O0\n%s\n"
                      "--- -O1\n%s", cases[i], r0.out, r1.out);
    }
    arena_destroy(a);
}

/* A program sees its command line arguments. */
TEST(system, command_line_arguments_reach_the_program)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *exe = build_case(a, dir, "args");
    const char *run[] = { exe, "one", "two", NULL };
    ProcResult r;
    run_argv(a, &r, run, dir);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "argc 3") != NULL);
    CHECK(strstr(r.out, "arg 1 one") != NULL);
    CHECK(strstr(r.out, "arg 2 two") != NULL);
    arena_destroy(a);
}

/* The exit status of the compiled program is preserved. */
TEST(system, exit_status_is_preserved)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *exe = build_case(a, dir, "exitcode");
    const char *run[] = { exe, NULL };
    ProcResult r;
    run_argv(a, &r, run, dir);
    CHECK_EQ(r.exit_code, 7);
    CHECK_STR_EQ(r.out, "exiting\n");
    arena_destroy(a);
}

/* Several inputs, compiled separately and linked by ncc. */
TEST(system, multiple_inputs)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *lib = test_path_join(a, dir, "lib.c");
    char *main_src = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(lib, "int triple(int x) { return x * 3; }\n"
                                 "double half(double x) { return x / 2; }\n"));
    REQUIRE(test_write_text(main_src,
                            "#include <stdio.h>\n"
                            "int triple(int);\n"
                            "double half(double);\n"
                            "int main(void) { printf(\"%d %g\\n\", triple(14), half(9.0));"
                            " return 0; }\n"));
    char *exe = test_path_join(a, dir, "prog");
    const char *args[] = { lib, main_src, "-o", exe, NULL };
    ProcResult r;
    run_ncc(a, &r, args);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "ncc failed:\n%s", r.err);
    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_argv(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK_STR_EQ(rr.out, "42 4.5\n");

    /* and as separate objects */
    char *o1 = test_path_join(a, dir, "lib.o");
    char *o2 = test_path_join(a, dir, "main.o");
    char *exe2 = test_path_join(a, dir, "prog2");
    const char *c1[] = { "-c", lib, "-o", o1, NULL };
    const char *c2[] = { "-c", main_src, "-o", o2, NULL };
    const char *l[] = { o1, o2, "-o", exe2, NULL };
    run_ncc(a, &r, c1);
    CHECK_EQ(r.exit_code, 0);
    run_ncc(a, &r, c2);
    CHECK_EQ(r.exit_code, 0);
    run_ncc(a, &r, l);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "linking failed:\n%s", r.err);
    const char *run2[] = { exe2, NULL };
    run_argv(a, &rr, run2, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK_STR_EQ(rr.out, "42 4.5\n");
    arena_destroy(a);
}

/* Preprocessor and assembler options affect the result. */
TEST(system, preprocessor_options)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *inc = test_path_join(a, dir, "inc");
    REQUIRE(test_mkdir(inc));
    REQUIRE(test_write_text(test_path_join(a, inc, "value.h"), "#define VALUE 21\n"));
    char *src = test_path_join(a, dir, "t.c");
    REQUIRE(test_write_text(src, "#include <value.h>\n"
                                 "#include <stdio.h>\n"
                                 "int main(void) { printf(\"%d %d\\n\", VALUE, EXTRA);"
                                 " return 0; }\n"));
    char *exe = test_path_join(a, dir, "t");
    const char *args[] = { "-I", inc, "-D", "EXTRA=2", src, "-o", exe, NULL };
    ProcResult r;
    run_ncc(a, &r, args);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "ncc failed:\n%s", r.err);
    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_argv(a, &rr, run, dir);
    CHECK_STR_EQ(rr.out, "21 2\n");

    /* -U removes a definition */
    const char *args2[] = { "-I", inc, "-D", "EXTRA=2", "-U", "EXTRA", "-E", "-P", src, NULL };
    run_ncc(a, &r, args2);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "EXTRA") != NULL);

    /* without -I the header is not found */
    const char *args3[] = { "-D", "EXTRA=2", "-fsyntax-only", src, NULL };
    run_ncc(a, &r, args3);
    CHECK(r.exit_code != 0);
    CHECK(strstr(r.err, "value.h") != NULL);

    /* -nostdinc hides the bundled headers */
    const char *args4[] = { "-I", inc, "-D", "EXTRA=2", "-nostdinc", "-fsyntax-only", src, NULL };
    run_ncc(a, &r, args4);
    CHECK(r.exit_code != 0);
    CHECK(strstr(r.err, "stdio.h") != NULL);
    arena_destroy(a);
}

/* The assembly stage produces something the assembler and linker accept. */
TEST(system, assembly_and_object_stages)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = rel_case(a, "hello", ".c");
    char *asm_path = test_path_join(a, dir, "hello.s");
    char *obj = test_path_join(a, dir, "hello.o");
    char *exe = test_path_join(a, dir, "hello");

    const char *s[] = { "-S", src, "-o", asm_path, NULL };
    ProcResult r;
    run_ncc(a, &r, s);
    CHECK_EQ(r.exit_code, 0);
    REQUIRE(test_file_exists(asm_path));

    const char *c[] = { "-c", src, "-o", obj, NULL };
    run_ncc(a, &r, c);
    CHECK_EQ(r.exit_code, 0);
    REQUIRE(test_file_exists(obj));

    const char *link[] = { "cc", "-arch", "x86_64", obj, "-o", exe, NULL };
    run_argv(a, &r, link, test_src_root());
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "linking failed:\n%s", r.err);
    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_argv(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK(strstr(rr.out, "hello, world") != NULL);
    arena_destroy(a);
}

/* Invalid programs are rejected with a diagnostic and a non-zero status. */
TEST(system, diagnostics_and_exit_codes)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);

    struct {
        const char *src;
        const char *expect;
    } bad[] = {
        { "int main(void) { return undefined_thing; }\n", "undefined_thing" },
        { "int main(void) { return 1 }\n", "expected" },
        { "int main(void) { int x = \"string\"; return x; }\n", "pointer" },
        { "int f(void) { return 1; }\nint f(void) { return 2; }\n", "redefinition" },
        { "int main(void) { undeclared_function(); return 0; }\n", "implicit declaration" },
        { "struct S; int main(void) { struct S s; return 0; }\n", "incomplete" },
        { "int main(void) { int a[3]; return a[1,2,3,]; }\n", "" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char *src = test_path_join(a, dir, "bad.c");
        REQUIRE(test_write_text(src, bad[i].src));
        char *obj = test_path_join(a, dir, "bad.o");
        const char *args[] = { "-c", src, "-o", obj, NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        if (r.exit_code == 0)
            test_fail(__FILE__, __LINE__, "ncc accepted an invalid program:\n%s", bad[i].src);
        CHECK_EQ(r.exit_code, 1);
        if (bad[i].expect[0] && strstr(r.err, bad[i].expect) == NULL)
            test_fail(__FILE__, __LINE__, "diagnostic for `%s` lacks `%s`:\n%s", bad[i].src,
                      bad[i].expect, r.err);
        CHECK(!test_file_exists(obj));
    }

    /* a missing input file */
    const char *missing[] = { "-c", test_path_join(a, dir, "nope.c"), NULL };
    ProcResult r;
    run_ncc(a, &r, missing);
    CHECK(r.exit_code != 0);
    CHECK(strstr(r.err, "nope.c") != NULL);

    /* an unknown option is a usage error */
    const char *unknown[] = { "--frobnicate", rel_case(a, "hello", ".c"), NULL };
    run_ncc(a, &r, unknown);
    CHECK_EQ(r.exit_code, 2);
    arena_destroy(a);
}

/* The environment selects the bundled headers and the assembler. */
TEST(system, environment_overrides)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = rel_case(a, "hello", ".c");
    char *exe = test_path_join(a, dir, "hello");

    /* an empty include directory makes the bundled headers unavailable */
    ProcResult r;
    const char *shell[] = { "/bin/sh", "-c",
                            arena_printf(a, "NCC_INCLUDE_DIR=/nonexistent %s -fsyntax-only %s",
                                         test_ncc_bin(), src),
                            NULL };
    run_argv(a, &r, shell, test_src_root());
    CHECK(r.exit_code != 0);
    CHECK(strstr(r.err, "stdio.h") != NULL);

    /* NCC_CC names the assembler and linker */
    const char *shell2[] = { "/bin/sh", "-c",
                             arena_printf(a, "NCC_CC=cc %s %s -o %s", test_ncc_bin(), src, exe),
                             NULL };
    run_argv(a, &r, shell2, test_src_root());
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "NCC_CC build failed:\n%s", r.err);
    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_argv(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK(strstr(rr.out, "hello, world") != NULL);
    arena_destroy(a);
}

/* The compiler is usable from another working directory. */
TEST(system, works_from_another_directory)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_src_path(a, rel_case(a, "hello", ".c"));
    char *exe = test_path_join(a, dir, "hello");
    const char *args[] = { src, "-o", exe, NULL };
    ProcResult r;
    run_ncc(a, &r, args);
    CHECK_EQ(r.exit_code, 0);
    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_argv(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK(strstr(rr.out, "hello, world") != NULL);
    arena_destroy(a);
}

void register_system_tests(TestRegistry *r)
{
    TEST_ADD(r, system, cases_produce_expected_output);
    TEST_ADD(r, system, cases_agree_with_the_system_compiler);
    TEST_ADD(r, system, optimisation_preserves_the_output);
    TEST_ADD(r, system, command_line_arguments_reach_the_program);
    TEST_ADD(r, system, exit_status_is_preserved);
    TEST_ADD(r, system, multiple_inputs);
    TEST_ADD(r, system, preprocessor_options);
    TEST_ADD(r, system, assembly_and_object_stages);
    TEST_ADD(r, system, diagnostics_and_exit_codes);
    TEST_ADD(r, system, environment_overrides);
    TEST_ADD(r, system, works_from_another_directory);
}
