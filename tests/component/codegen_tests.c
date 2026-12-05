/* Component tests for code generation: the ncc binary with -S, -c and
   linking, compared against golden files and against the system compiler. */
#include "testlib/test.h"
#include "testlib/helpers.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util/arena.h"
#include "util/vec.h"

static const char *const fixture_names[] = { "basic", "aggregates", "floats", "control", "data",
                                             NULL };

static char *rel_fixture(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/component/fixtures/codegen/%s%s", name, ext);
}

static char *rel_expected(Arena *a, const char *name, const char *ext)
{
    return arena_printf(a, "tests/component/expected/codegen/%s%s", name, ext);
}

/* Runs ncc from the source root with the given arguments. */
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

static void run_tool(Arena *a, ProcResult *res, const char *const *args, const char *cwd)
{
    Vec v;
    vec_init(&v, a, sizeof(char *));
    for (size_t i = 0; args[i]; i++)
        vec_push_val(&v, char *, (char *)args[i]);
    vec_push_val(&v, char *, NULL);
    if (!proc_run(a, vec_data(&v, char *), cwd, 60000, res))
        test_fail(__FILE__, __LINE__, "cannot run %s", args[0]);
}

/* Every fixture compiles to assembly that the system assembler accepts. */
TEST(codegen, assembly_is_accepted_by_the_assembler)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = rel_fixture(a, fixture_names[i], ".c");
        char *asm_path = test_path_join(a, dir, "out.s");
        const char *args[] = { "-S", src, "-o", asm_path, NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        if (r.exit_code != 0)
            test_fail(__FILE__, __LINE__, "ncc -S failed for %s:\n%s", src, r.err);

        const char *as[] = { "cc", "-arch", "x86_64", "-c", asm_path, "-o",
                             test_path_join(a, dir, "out.o"), NULL };
        ProcResult ar;
        run_tool(a, &ar, as, test_src_root());
        if (ar.exit_code != 0)
            test_fail(__FILE__, __LINE__, "assembler rejected %s:\n%s", src, ar.err);
    }
    arena_destroy(a);
}

/* The assembly of every fixture matches its golden file. */
TEST(codegen, assembly_matches_golden)
{
    Arena *a = arena_create(0);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = rel_fixture(a, fixture_names[i], ".c");
        const char *args[] = { "-S", src, "-o", "-", NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        CHECK_EQ(r.exit_code, 0);
        char *golden = test_src_path(a, rel_expected(a, fixture_names[i], ".s"));
        test_golden(a, golden, r.out, r.out_len);
    }
    arena_destroy(a);
}

/* The IR dump of every fixture matches its golden file. */
TEST(codegen, ir_matches_golden)
{
    Arena *a = arena_create(0);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = rel_fixture(a, fixture_names[i], ".c");
        const char *args[] = { "-dump-ir", src, NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        CHECK_EQ(r.exit_code, 0);
        char *golden = test_src_path(a, rel_expected(a, fixture_names[i], ".ir"));
        test_golden(a, golden, r.out, r.out_len);
    }
    arena_destroy(a);
}

/* Every fixture compiles, links and runs; it reports the number of failed
   checks as its exit status, which must be zero. */
TEST(codegen, fixtures_compile_link_and_run)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = rel_fixture(a, fixture_names[i], ".c");
        char *exe = test_path_join(a, dir, fixture_names[i]);
        const char *args[] = { src, "-o", exe, NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        if (r.exit_code != 0)
            test_fail(__FILE__, __LINE__, "ncc failed for %s:\n%s", src, r.err);
        const char *run[] = { exe, NULL };
        ProcResult rr;
        run_tool(a, &rr, run, dir);
        if (rr.exit_code != 0)
            test_fail(__FILE__, __LINE__, "%s reported %d failures:\n%s", src, rr.exit_code,
                      rr.out);
        CHECK_STR_EQ(rr.out, "");
    }
    arena_destroy(a);
}

/* Every fixture also runs correctly when optimised. */
TEST(codegen, fixtures_run_when_optimised)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = rel_fixture(a, fixture_names[i], ".c");
        char *exe = test_path_join(a, dir, fixture_names[i]);
        const char *args[] = { "-O1", src, "-o", exe, NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        if (r.exit_code != 0)
            test_fail(__FILE__, __LINE__, "ncc -O1 failed for %s:\n%s", src, r.err);
        const char *run[] = { exe, NULL };
        ProcResult rr;
        run_tool(a, &rr, run, dir);
        if (rr.exit_code != 0)
            test_fail(__FILE__, __LINE__, "%s at -O1 reported %d failures:\n%s", src,
                      rr.exit_code, rr.out);
        CHECK_STR_EQ(rr.out, "");
    }
    arena_destroy(a);
}

/* The optimised IR of every fixture matches its golden file. */
TEST(codegen, optimised_ir_matches_golden)
{
    Arena *a = arena_create(0);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = rel_fixture(a, fixture_names[i], ".c");
        const char *args[] = { "-O1", "-dump-ir", src, NULL };
        ProcResult r;
        run_ncc(a, &r, args);
        CHECK_EQ(r.exit_code, 0);
        char *golden = test_src_path(a, rel_expected(a, fixture_names[i], ".O1.ir"));
        test_golden(a, golden, r.out, r.out_len);
    }
    arena_destroy(a);
}

/* The same fixtures built by the system compiler must agree. */
TEST(codegen, fixtures_agree_with_the_system_compiler)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    for (size_t i = 0; fixture_names[i]; i++) {
        char *src = test_src_path(a, rel_fixture(a, fixture_names[i], ".c"));
        char *exe = test_path_join(a, dir, "cc_out");
        const char *args[] = { "cc", "-std=c99", "-arch", "x86_64", src, "-o", exe, NULL };
        ProcResult r;
        run_tool(a, &r, args, test_src_root());
        if (r.exit_code != 0) {
            test_skip("the system compiler cannot build the fixture");
            return;
        }
        const char *run[] = { exe, NULL };
        ProcResult rr;
        run_tool(a, &rr, run, dir);
        CHECK_EQ(rr.exit_code, 0);
    }
    arena_destroy(a);
}

/* -c produces an object file that the system linker accepts. */
TEST(codegen, objects_link_with_the_system_linker)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *obj = test_path_join(a, dir, "basic.o");
    char *exe = test_path_join(a, dir, "basic");
    const char *args[] = { "-c", rel_fixture(a, "basic", ".c"), "-o", obj, NULL };
    ProcResult r;
    run_ncc(a, &r, args);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "ncc -c failed:\n%s", r.err);
    REQUIRE(test_file_exists(obj));

    const char *link[] = { "cc", "-arch", "x86_64", obj, "-o", exe, NULL };
    ProcResult lr;
    run_tool(a, &lr, link, test_src_root());
    if (lr.exit_code != 0)
        test_fail(__FILE__, __LINE__, "linking failed:\n%s", lr.err);

    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_tool(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    arena_destroy(a);
}

/* Several translation units, compiled separately and linked together. */
TEST(codegen, separate_translation_units_link)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *lib_src = test_path_join(a, dir, "lib.c");
    char *main_src = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(lib_src,
                            "int twice(int x) { return x * 2; }\n"
                            "struct P { int a, b; };\n"
                            "struct P make(int a, int b) { struct P p = { a, b }; return p; }\n"
                            "int sum(struct P p) { return p.a + p.b; }\n"
                            "int vsum(int n, ...);\n"));
    REQUIRE(test_write_text(main_src,
                            "#include <stdio.h>\n"
                            "int twice(int x);\n"
                            "struct P { int a, b; };\n"
                            "struct P make(int a, int b);\n"
                            "int sum(struct P p);\n"
                            "int main(void) {\n"
                            "    struct P p = make(2, 3);\n"
                            "    printf(\"%d %d %d\\n\", twice(21), sum(p), p.a * p.b);\n"
                            "    return 0;\n"
                            "}\n"));
    char *obj1 = test_path_join(a, dir, "lib.o");
    char *obj2 = test_path_join(a, dir, "main.o");
    char *exe = test_path_join(a, dir, "prog");
    const char *a1[] = { "-c", lib_src, "-o", obj1, NULL };
    const char *a2[] = { "-c", main_src, "-o", obj2, NULL };
    const char *a3[] = { obj1, obj2, "-o", exe, NULL };
    ProcResult r;
    run_ncc(a, &r, a1);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "compiling lib.c failed:\n%s", r.err);
    run_ncc(a, &r, a2);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "compiling main.c failed:\n%s", r.err);
    run_ncc(a, &r, a3);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "linking failed:\n%s", r.err);

    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_tool(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK_STR_EQ(rr.out, "42 5 6\n");
    arena_destroy(a);
}

/* Objects compiled by ncc interoperate with objects compiled by the system
   compiler: the argument and return conventions must agree. */
TEST(codegen, abi_interoperates_with_the_system_compiler)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    /* The library is built by ncc, the caller by the system compiler. */
    char *lib_src = test_path_join(a, dir, "lib.c");
    char *main_src = test_path_join(a, dir, "main.c");
    REQUIRE(test_write_text(lib_src,
                            "struct P { int a, b; };\n"
                            "struct M { int i; double d; };\n"
                            "struct B { int v[8]; };\n"
                            "struct P mk_p(int a, int b) { struct P p = { a, b }; return p; }\n"
                            "int sum_p(struct P p) { return p.a + p.b; }\n"
                            "struct M mk_m(int i, double d) { struct M m = { i, d }; return m; }\n"
                            "double sum_m(struct M m) { return m.i + m.d; }\n"
                            "struct B mk_b(int s) { struct B b; for (int i = 0; i < 8; i++)"
                            " b.v[i] = s + i; return b; }\n"
                            "int sum_b(struct B b) { int t = 0; for (int i = 0; i < 8; i++)"
                            " t += b.v[i]; return t; }\n"
                            "double many(int a, double b, int c, double d, int e, double f,\n"
                            "            int g, double h, int i, double j) {\n"
                            "    return a + b + c + d + e + f + g + h + i + j;\n"
                            "}\n"
                            "int vsum(int n, ...) {\n"
                            "    __builtin_va_list ap;\n"
                            "    __builtin_va_start(ap, n);\n"
                            "    int t = 0;\n"
                            "    for (int i = 0; i < n; i++) t += __builtin_va_arg(ap, int);\n"
                            "    __builtin_va_end(ap);\n"
                            "    return t;\n"
                            "}\n"));
    REQUIRE(test_write_text(main_src,
                            "#include <stdio.h>\n"
                            "#include <stdarg.h>\n"
                            "struct P { int a, b; };\n"
                            "struct M { int i; double d; };\n"
                            "struct B { int v[8]; };\n"
                            "struct P mk_p(int, int);\n"
                            "int sum_p(struct P);\n"
                            "struct M mk_m(int, double);\n"
                            "double sum_m(struct M);\n"
                            "struct B mk_b(int);\n"
                            "int sum_b(struct B);\n"
                            "double many(int, double, int, double, int, double, int, double,"
                            " int, double);\n"
                            "int vsum(int, ...);\n"
                            "int main(void) {\n"
                            "    struct P p = mk_p(3, 4);\n"
                            "    struct M m = mk_m(2, 0.5);\n"
                            "    struct B b = mk_b(10);\n"
                            "    printf(\"%d %d\\n\", p.a, p.b);\n"
                            "    printf(\"%d %d\\n\", sum_p(p), sum_p(mk_p(1, 2)));\n"
                            "    printf(\"%d %g %g\\n\", m.i, m.d, sum_m(m));\n"
                            "    printf(\"%d %d\\n\", b.v[0], sum_b(b));\n"
                            "    printf(\"%g\\n\", many(1, 2.5, 3, 4.5, 5, 6.5, 7, 8.5, 9, 10.5));\n"
                            "    printf(\"%d\\n\", vsum(3, 10, 20, 30));\n"
                            "    return 0;\n"
                            "}\n"));

    /* ncc library, system compiler caller */
    char *lib_obj = test_path_join(a, dir, "lib_ncc.o");
    char *main_obj = test_path_join(a, dir, "main_cc.o");
    char *exe = test_path_join(a, dir, "interop");
    const char *a1[] = { "-c", lib_src, "-o", lib_obj, NULL };
    ProcResult r;
    run_ncc(a, &r, a1);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "ncc could not compile the library:\n%s", r.err);
    const char *a2[] = { "cc", "-std=c99", "-arch", "x86_64", "-c", main_src, "-o", main_obj,
                         NULL };
    run_tool(a, &r, a2, test_src_root());
    if (r.exit_code != 0) {
        test_skip("the system compiler cannot build the caller");
        arena_destroy(a);
        return;
    }
    const char *a3[] = { "cc", "-arch", "x86_64", lib_obj, main_obj, "-o", exe, NULL };
    run_tool(a, &r, a3, test_src_root());
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "linking failed:\n%s", r.err);
    const char *run[] = { exe, NULL };
    ProcResult rr;
    run_tool(a, &rr, run, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK_STR_EQ(rr.out, "3 4\n"
                         "7 3\n"
                         "2 0.5 2.5\n"
                         "10 108\n"
                         "57.5\n"
                         "60\n");

    /* and the other way round: system compiler library, ncc caller */
    char *lib_obj_cc = test_path_join(a, dir, "lib_cc.o");
    char *main_obj_ncc = test_path_join(a, dir, "main_ncc.o");
    char *exe2 = test_path_join(a, dir, "interop2");
    const char *b1[] = { "cc", "-std=c99", "-arch", "x86_64", "-c", lib_src, "-o", lib_obj_cc,
                         NULL };
    run_tool(a, &r, b1, test_src_root());
    if (r.exit_code != 0) {
        test_skip("the system compiler cannot build the library");
        arena_destroy(a);
        return;
    }
    const char *b2[] = { "-c", main_src, "-o", main_obj_ncc, NULL };
    run_ncc(a, &r, b2);
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "ncc could not compile the caller:\n%s", r.err);
    const char *b3[] = { "cc", "-arch", "x86_64", lib_obj_cc, main_obj_ncc, "-o", exe2, NULL };
    run_tool(a, &r, b3, test_src_root());
    if (r.exit_code != 0)
        test_fail(__FILE__, __LINE__, "linking failed:\n%s", r.err);
    const char *run2[] = { exe2, NULL };
    run_tool(a, &rr, run2, dir);
    CHECK_EQ(rr.exit_code, 0);
    CHECK_STR_EQ(rr.out, "3 4\n"
                         "7 3\n"
                         "2 0.5 2.5\n"
                         "10 108\n"
                         "57.5\n"
                         "60\n");
    arena_destroy(a);
}

/* A program that must be rejected: no object file, non-zero status and a
   diagnostic on stderr. */
TEST(codegen, errors_stop_the_compilation)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = test_path_join(a, dir, "bad.c");
    REQUIRE(test_write_text(src, "int main(void) { return undefined_thing; }\n"));
    char *obj = test_path_join(a, dir, "bad.o");
    const char *args[] = { "-c", src, "-o", obj, NULL };
    ProcResult r;
    run_ncc(a, &r, args);
    CHECK(r.exit_code != 0);
    CHECK(strstr(r.err, "undefined_thing") != NULL);
    CHECK(!test_file_exists(obj));
    arena_destroy(a);
}

/* The driver stages produce the files they promise. */
TEST(codegen, driver_stages)
{
    Arena *a = arena_create(0);
    char *dir = test_tmpdir(a);
    REQUIRE(dir != NULL);
    char *src = rel_fixture(a, "basic", ".c");

    /* -E writes preprocessed text to stdout */
    const char *e[] = { "-E", "-P", src, NULL };
    ProcResult r;
    run_ncc(a, &r, e);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "int add(int a, int b)") != NULL);

    /* -S writes assembly to the -o file */
    char *asm_path = test_path_join(a, dir, "basic.s");
    const char *s[] = { "-S", src, "-o", asm_path, NULL };
    run_ncc(a, &r, s);
    CHECK_EQ(r.exit_code, 0);
    REQUIRE(test_file_exists(asm_path));
    size_t len = 0;
    char *text = test_read_file(a, asm_path, &len);
    REQUIRE(text != NULL);
    CHECK(strstr(text, "_add:") != NULL);

    /* -fsyntax-only writes nothing */
    const char *f[] = { "-fsyntax-only", src, NULL };
    run_ncc(a, &r, f);
    CHECK_EQ(r.exit_code, 0);
    CHECK_STR_EQ(r.out, "");

    /* --version and --help succeed */
    const char *v[] = { "--version", NULL };
    run_ncc(a, &r, v);
    CHECK_EQ(r.exit_code, 0);
    const char *h[] = { "--help", NULL };
    run_ncc(a, &r, h);
    CHECK_EQ(r.exit_code, 0);
    CHECK(strstr(r.out, "usage: ncc") != NULL);

    /* an unknown option is a usage error */
    const char *u[] = { "--no-such-option", src, NULL };
    run_ncc(a, &r, u);
    CHECK_EQ(r.exit_code, 2);
    arena_destroy(a);
}

void register_codegen_component_tests(TestRegistry *r)
{
    TEST_ADD(r, codegen, assembly_is_accepted_by_the_assembler);
    TEST_ADD(r, codegen, assembly_matches_golden);
    TEST_ADD(r, codegen, ir_matches_golden);
    TEST_ADD(r, codegen, fixtures_compile_link_and_run);
    TEST_ADD(r, codegen, fixtures_agree_with_the_system_compiler);
    TEST_ADD(r, codegen, fixtures_run_when_optimised);
    TEST_ADD(r, codegen, optimised_ir_matches_golden);
    TEST_ADD(r, codegen, objects_link_with_the_system_linker);
    TEST_ADD(r, codegen, separate_translation_units_link);
    TEST_ADD(r, codegen, abi_interoperates_with_the_system_compiler);
    TEST_ADD(r, codegen, errors_stop_the_compilation);
    TEST_ADD(r, codegen, driver_stages);
}
