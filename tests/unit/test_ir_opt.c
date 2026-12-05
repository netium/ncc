/* Unit tests for the optimisation passes: constant folding, copy propagation,
   dead code elimination and the peephole, plus the `-O1` pipeline. */
#include "testlib/test.h"
#include "testlib/testutil.h"

#include <stdlib.h>
#include <string.h>

static FrontEnd *g_fe;

static void setup(void)
{
    g_fe = front_end_new();
}

static void teardown(void)
{
    front_end_free(g_fe);
    g_fe = NULL;
}

static void has_opt(const char *src, const char *fragment)
{
    char *text = ir_text_opt(g_fe, src, 1);
    REQUIRE(text != NULL);
    if (strstr(text, fragment) == NULL)
        test_fail(__FILE__, __LINE__, "optimised IR of `%s` lacks `%s`:\n%s", src, fragment,
                  text);
    free(text);
}

static void lacks_opt(const char *src, const char *fragment)
{
    char *text = ir_text_opt(g_fe, src, 1);
    REQUIRE(text != NULL);
    if (strstr(text, fragment) != NULL)
        test_fail(__FILE__, __LINE__, "optimised IR of `%s` unexpectedly contains `%s`:\n%s",
                  src, fragment, text);
    free(text);
}

static int count_str(const char *text, const char *needle)
{
    int n = 0;
    size_t len = strlen(needle);
    for (const char *p = text; (p = strstr(p, needle)) != NULL; p += len)
        n++;
    return n;
}

TEST(opt, folds_integer_arithmetic)
{
    setup();
    has_opt("int f(void) { return 2 * 3 + 1; }", "ret 7");
    has_opt("int f(void) { return 7 / 2; }", "ret 3");
    has_opt("int f(void) { return 1 << 4; }", "ret 16");
    has_opt("int f(void) { return 0xff & 0x0f; }", "ret 15");
    /* -7 % 2 is -1, which the printer shows as the unsigned pattern */
    has_opt("int f(void) { return -7 % 2; }", "ret 4294967295");
    /* unsigned division does not trap on the sign bit */
    has_opt("unsigned f(void) { return 4294967295u / 3u; }", "ret 1431655765");
    teardown();
}

TEST(opt, folds_comparisons)
{
    setup();
    has_opt("int f(void) { return 1 < 2; }", "ret 1");
    has_opt("int f(void) { return 2 < 1; }", "ret 0");
    has_opt("int f(void) { return 1 == 1; }", "ret 1");
    has_opt("int f(void) { return 3u > 2u; }", "ret 1");
    has_opt("int f(void) { return 1.5 < 2.5; }", "ret 1");
    teardown();
}

TEST(opt, folds_conversions)
{
    setup();
    has_opt("long f(void) { return (long)3; }", "ret 3");
    has_opt("int f(void) { return (int)3.9; }", "ret 3");
    has_opt("double f(void) { return (double)3; }", "ret 3");
    has_opt("unsigned char f(void) { return (unsigned char)300; }", "ret 44");
    teardown();
}

TEST(opt, applies_algebraic_identities)
{
    setup();
    lacks_opt("int f(int a) { return a * 1 + 0; }", "mul i32");
    lacks_opt("int f(int a) { return a * 1 + 0; }", "add i32");
    lacks_opt("int f(int a) { return (a - 0) ^ 0; }", "sub i32");
    lacks_opt("int f(int a) { return (a - 0) ^ 0; }", "xor i32");
    has_opt("int f(int a) { return a & 0; }", "ret 0");
    has_opt("int f(int a) { return a | -1; }", "ret 4294967295");
    teardown();
}

TEST(opt, folds_constant_branches)
{
    setup();
    lacks_opt("int f(int a) { if (1) return a; return 0; }", "br void");
    has_opt("int f(int a) { if (1) return a; return 0; }", "jmp");
    lacks_opt("int f(int a) { while (0) { a++; } return a; }", "br void");
    teardown();
}

TEST(opt, folds_constant_switches)
{
    setup();
    lacks_opt("int f(void) { switch (2) { case 1: return 1; case 2: return 2;"
             " default: return 0; } }",
             "switch");
    has_opt("int f(void) { switch (2) { case 1: return 1; case 2: return 2;"
            " default: return 0; } }",
            "ret 2");
    has_opt("int f(void) { switch (7) { case 1: return 1; default: return 0; } }", "ret 0");
    teardown();
}

TEST(opt, propagates_copies)
{
    setup();
    has_opt("int f(int a) { int x = a; return x; }", "ret %0");
    lacks_opt("int f(int a) { int x = a; return x; }", "mov i32 %0");
    has_opt("int f(int a) { int x = a; int y = x; return y; }", "ret %0");
    teardown();
}

TEST(opt, removes_dead_code)
{
    setup();
    lacks_opt("int f(int a) { (void)(a * 2); return a; }", "mul i32");
    lacks_opt("int f(int a) { (void)(a + 1); return a; }", "add i32");
    /* an unused call is a side effect and stays */
    has_opt("int g(void); int f(void) { g(); return 0; }", "call i32 @g");
    /* a store is a side effect and stays */
    has_opt("int g(int *); int f(int *p) { *p = 1; return 0; }", "store i32");
    teardown();
}

TEST(opt, removes_unreachable_blocks)
{
    setup();
    lacks_opt("int f(int a) { if (1) return a; return 0; }", "ret 0");
    lacks_opt("int f(int a) { return a; return 0; }", "ret 0");
    teardown();
}

TEST(opt, removes_redundant_loads)
{
    setup();
    /* the load of x repeats the store to x */
    lacks_opt("int f(int a) { int x = a; int y = x; return y; }", "load i32 [slot1]");
    /* but a store in between invalidates the remembered value */
    has_opt("int f(int a, int b) { int x = a; x = b; int y = x; return y; }",
            "load i32 [slot1]");
    teardown();
}

TEST(opt, simplifies_jumps)
{
    setup();
    char *plain = ir_text_of(g_fe, "int f(int a) { if (a) { } return 1; }");
    char *opt = ir_text_opt(g_fe, "int f(int a) { if (a) { } return 1; }", 1);
    REQUIRE(plain != NULL && opt != NULL);
    CHECK(count_str(opt, "jmp") < count_str(plain, "jmp"));
    free(plain);
    free(opt);
    teardown();
}

TEST(opt, keeps_volatile_accesses)
{
    setup();
    has_opt("void f(volatile int *p) { (void)*p; }", "volatile");
    has_opt("volatile int g; int f(void) { return g; }", "volatile");
    has_opt("volatile int g; void f(void) { g = 1; }", "volatile");
    has_opt("struct S { volatile int x; }; int f(struct S *s) { return s->x; }", "volatile");
    teardown();
}

TEST(opt, level_zero_runs_no_passes)
{
    setup();
    const char *src = "int f(int a) { int x = a * 1 + 0; if (1) return x; return 0; }";
    char *plain = ir_text_of(g_fe, src);
    char *same = ir_text_opt(g_fe, src, 0);
    REQUIRE(plain != NULL && same != NULL);
    CHECK_STR_EQ(plain, same);
    free(plain);
    free(same);
    teardown();
}

TEST(opt, pipeline_is_stable)
{
    setup();
    /* a second run over already optimised IR must not change it */
    const char *src = "int f(int a) { int x = a * 2; int y = x + 1; return y + x; }";
    char *once = ir_text_opt(g_fe, src, 1);
    char *twice = ir_text_opt(g_fe, src, 1);
    REQUIRE(once != NULL && twice != NULL);
    CHECK_STR_EQ(once, twice);
    free(once);
    free(twice);
    teardown();
}

TEST(opt, does_not_break_aggregates_or_calls)
{
    setup();
    has_opt("struct P { int x, y; };\n"
            "struct P mk(int a, int b) { struct P p = { a, b }; return p; }\n"
            "int sum(struct P p) { return p.x + p.y; }\n"
            "int f(void) { return sum(mk(1, 2)); }",
            "call i32 @sum");
    has_opt("struct P { int x, y; };\n"
            "struct P mk(int a, int b) { struct P p = { a, b }; return p; }",
            "memcpy");
    teardown();
}

void register_ir_opt_tests(TestRegistry *r)
{
    TEST_ADD(r, opt, folds_integer_arithmetic);
    TEST_ADD(r, opt, folds_comparisons);
    TEST_ADD(r, opt, folds_conversions);
    TEST_ADD(r, opt, applies_algebraic_identities);
    TEST_ADD(r, opt, folds_constant_branches);
    TEST_ADD(r, opt, folds_constant_switches);
    TEST_ADD(r, opt, propagates_copies);
    TEST_ADD(r, opt, removes_dead_code);
    TEST_ADD(r, opt, removes_unreachable_blocks);
    TEST_ADD(r, opt, removes_redundant_loads);
    TEST_ADD(r, opt, simplifies_jumps);
    TEST_ADD(r, opt, keeps_volatile_accesses);
    TEST_ADD(r, opt, level_zero_runs_no_passes);
    TEST_ADD(r, opt, pipeline_is_stable);
    TEST_ADD(r, opt, does_not_break_aggregates_or_calls);
}
