/* Unit tests for the intermediate representation: lowering of the typed
   syntax tree and the textual dump. */
#include "testlib/test.h"
#include "testlib/testutil.h"

#include <stdio.h>
#include <string.h>

#include "ir/ir.h"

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

/* Asserts that the IR of src contains the fragment. */
static void has_ir(const char *src, const char *fragment)
{
    char *text = ir_text_of(g_fe, src);
    REQUIRE(text != NULL);
    if (strstr(text, fragment) == NULL)
        test_fail(__FILE__, __LINE__, "IR of `%s` lacks `%s`:\n%s", src, fragment, text);
    free(text);
}

static void lacks_ir(const char *src, const char *fragment)
{
    char *text = ir_text_of(g_fe, src);
    REQUIRE(text != NULL);
    if (strstr(text, fragment) != NULL)
        test_fail(__FILE__, __LINE__, "IR of `%s` unexpectedly contains `%s`:\n%s", src,
                  fragment, text);
    free(text);
}

TEST(ir, arithmetic_and_return)
{
    setup();
    has_ir("int add(int a, int b) { return a + b; }", "func @add(slot0, slot1) -> i32");
    has_ir("int add(int a, int b) { return a + b; }", "%0 = load i32 [slot0]");
    has_ir("int add(int a, int b) { return a + b; }", "%2 = add i32 %0, %1");
    has_ir("int add(int a, int b) { return a + b; }", "ret %2");
    teardown();
}

TEST(ir, constants_are_folded_where_required)
{
    setup();
    /* an enumerator is an integer constant expression */
    has_ir("enum { A = 2 * 3 }; int f(void) { return A; }", "ret 6");
    /* an array bound is an integer constant expression */
    has_ir("int a[2 + 3];", "global @a : size 20 align 4");
    has_ir("int g(void) { int x = 4; return x; }", "store i32 [slot0], 4");
    /* an ordinary expression keeps its shape */
    has_ir("int f(void) { return 2 * 3 + 1; }", "mul i32 2, 3");
    teardown();
}

TEST(ir, globals_and_tentative_definitions)
{
    setup();
    has_ir("int g = 5;", "global @g : size 4 align 4 = 05000000");
    has_ir("int t;", "global @t : size 4 align 4 bss");
    has_ir("static int s = 1;", "global @s : size 4 align 4 static = 01000000");
    has_ir("const char *m = \"hi\";", "global @__str.0 : size 3 align 1 static const");
    has_ir("int a[3] = {1,2,3};", "global @a : size 12 align 4");
    /* a declaration without a definition emits nothing */
    lacks_ir("extern int e;", "global @e");
    teardown();
}

TEST(ir, calls_and_arguments)
{
    setup();
    has_ir("int f(int); int g(int x) { return f(x + 1); }", "call i32 @f");
    has_ir("int f(int, int); int g(void) { return f(1, 2); }", "call i32 @f(1, 2)");
    has_ir("int f(void); int g(void) { return f(); }", "call i32 @f()");
    teardown();
}

TEST(ir, aggregates_are_passed_by_address)
{
    setup();
    has_ir("struct P { int x, y; };\n"
           "struct P mk(int x, int y) { struct P p; p.x = x; p.y = y; return p; }",
           "func @mk(slot1, slot2) -> agg8 slot0");
    has_ir("struct P { int x, y; };\n"
           "struct P mk(int x, int y) { struct P p; p.x = x; p.y = y; return p; }",
           "memcpy void [slot0], [slot3], 8");
    has_ir("struct P { int x, y; };\nint sum(struct P p) { return p.x + p.y; }",
           "load i32 [slot0 +4]");
    teardown();
}

TEST(ir, control_flow)
{
    setup();
    has_ir("int f(int n) { int t = 0; for (int i = 0; i < n; i++) t += i; return t; }",
           "cmp i32 slt %0, %1");
    has_ir("int f(int n) { int t = 0; for (int i = 0; i < n; i++) t += i; return t; }",
           "br void %2, bb2, bb4");
    has_ir("int f(int n) { int t = 0; for (int i = 0; i < n; i++) t += i; return t; }",
           "jmp bb1");
    has_ir("int f(int x) { if (x) return 1; return 2; }", "br void");
    has_ir("int f(int x) { while (x) x--; return x; }", "jmp bb1");
    teardown();
}

TEST(ir, switch_lists_its_cases)
{
    setup();
    has_ir("int f(int x) { switch (x) { case 1: return 1; case 2: return 2; default: return 0; } }",
           "switch void %0, default bb");
    has_ir("int f(int x) { switch (x) { case 1: return 1; case 2: return 2; default: return 0; } }",
           "1 -> bb");
    teardown();
}

TEST(ir, pointer_arithmetic_sign_extends_the_index)
{
    setup();
    has_ir("int *f(int *p, int i) { return p + i; }", "conv i64 sext %1");
    has_ir("int *f(int *p, int i) { return p + i; }", "mul i64 %3, %2");
    has_ir("int *f(int *p, int i) { return p + i; }", "add i64 %0, %4");
    has_ir("int f(int *p) { return *p; }", "load i32 [%0]");
    teardown();
}

TEST(ir, conversions_are_explicit)
{
    setup();
    has_ir("long f(int x) { return x; }", "conv i64 sext");
    has_ir("unsigned long f(unsigned x) { return x; }", "conv i64 zext");
    has_ir("int f(long x) { return (int)x; }", "conv i32 trunc");
    has_ir("double f(int x) { return x; }", "conv f64 si2f");
    has_ir("double f(unsigned x) { return x; }", "conv f64 ui2f");
    has_ir("int f(double x) { return (int)x; }", "conv i32 f2si");
    has_ir("unsigned f(double x) { return (unsigned)x; }", "conv i32 f2ui");
    has_ir("int f(_Bool b) { return b; }", "conv i32");
    /* a conversion between types of the same size needs no instruction */
    lacks_ir("unsigned f(int x) { return x; }", "conv");
    lacks_ir("int f(unsigned x) { return x; }", "conv");
    teardown();
}

TEST(ir, vla_uses_alloca)
{
    setup();
    has_ir("int f(int n) { int v[n]; return v[0]; }", "alloca i64");
    has_ir("int f(int n) { int v[n]; return v[0]; }", "store i64 [slot1], %3");
    has_ir("int f(int n) { int v[n]; return v[0]; }", "conv i64 sext %0");
    teardown();
}

TEST(ir, block_scope_statics_become_globals)
{
    setup();
    has_ir("int f(void) { static int c; return ++c; }", "global @f.c.0 : size 4 align 4 static bss");
    has_ir("int f(void) { static int c; return ++c; }", "load i32 [@f.c.0]");
    has_ir("int f(void) { static int c = 3; return c; }", "global @f.c.0 : size 4 align 4 static = 03000000");
    teardown();
}

TEST(ir, implicit_func_object)
{
    setup();
    has_ir("const char *f(void) { return __func__; }", "global @f.__func__");
    teardown();
}

TEST(ir, bit_fields_are_masked)
{
    setup();
    has_ir("struct B { unsigned a : 3; unsigned b : 5; };\n"
           "unsigned f(struct B *p) { return p->a; }",
           "shl i64");
    has_ir("struct B { unsigned a : 3; unsigned b : 5; };\n"
           "unsigned f(struct B *p) { return p->a; }",
           "lshr i64");
    teardown();
}

TEST(ir, variadic_calls_record_the_callee)
{
    setup();
    has_ir("int f(int (*g)(int, ...), int x) { return g(x, 1, 2); }", "call i32 %0");
    teardown();
}

void register_ir_tests(TestRegistry *r)
{
    TEST_ADD(r, ir, arithmetic_and_return);
    TEST_ADD(r, ir, constants_are_folded_where_required);
    TEST_ADD(r, ir, globals_and_tentative_definitions);
    TEST_ADD(r, ir, calls_and_arguments);
    TEST_ADD(r, ir, aggregates_are_passed_by_address);
    TEST_ADD(r, ir, control_flow);
    TEST_ADD(r, ir, switch_lists_its_cases);
    TEST_ADD(r, ir, pointer_arithmetic_sign_extends_the_index);
    TEST_ADD(r, ir, conversions_are_explicit);
    TEST_ADD(r, ir, vla_uses_alloca);
    TEST_ADD(r, ir, block_scope_statics_become_globals);
    TEST_ADD(r, ir, implicit_func_object);
    TEST_ADD(r, ir, bit_fields_are_masked);
    TEST_ADD(r, ir, variadic_calls_record_the_callee);
}
