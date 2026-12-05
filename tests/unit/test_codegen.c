/* Unit tests for code generation: the assembly produced for small functions
   and objects. */
#include "testlib/test.h"
#include "testlib/testutil.h"

#include <stdio.h>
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

static void has_asm(const char *src, const char *fragment)
{
    char *text = asm_text_of(g_fe, src);
    REQUIRE(text != NULL);
    if (strstr(text, fragment) == NULL)
        test_fail(__FILE__, __LINE__, "assembly of `%s` lacks `%s`:\n%s", src, fragment, text);
    free(text);
}

static void lacks_asm(const char *src, const char *fragment)
{
    char *text = asm_text_of(g_fe, src);
    REQUIRE(text != NULL);
    if (strstr(text, fragment) != NULL)
        test_fail(__FILE__, __LINE__, "assembly of `%s` unexpectedly contains `%s`:\n%s", src,
                  fragment, text);
    free(text);
}

/* The frame of every function must be a multiple of 16 bytes. */
static void check_frames(const char *src)
{
    char *text = asm_text_of(g_fe, src);
    REQUIRE(text != NULL);
    const char *p = text;
    while ((p = strstr(p, "subq $")) != NULL) {
        p += 6; /* strlen("subq $") */
        long size = strtol(p, (char **)&p, 10);
        if (size % 16 != 0)
            test_fail(__FILE__, __LINE__, "frame size %ld is not a multiple of 16 in:\n%s", size,
                      text);
    }
    free(text);
}

TEST(codegen, function_prologue_and_epilogue)
{
    setup();
    has_asm("int add(int a, int b) { return a + b; }", ".globl _add");
    has_asm("int add(int a, int b) { return a + b; }", "_add:");
    has_asm("int add(int a, int b) { return a + b; }", "pushq %rbp");
    has_asm("int add(int a, int b) { return a + b; }", "movq %rsp, %rbp");
    has_asm("int add(int a, int b) { return a + b; }", "leave");
    has_asm("int add(int a, int b) { return a + b; }", "retq");
    /* parameters arrive in registers and are stored into their slots */
    has_asm("int add(int a, int b) { return a + b; }", "movl %edi,");
    has_asm("int add(int a, int b) { return a + b; }", "movl %esi,");
    has_asm("int add(int a, int b) { return a + b; }", "addl");
    /* the result is returned in %eax */
    has_asm("int add(int a, int b) { return a + b; }", "movl %e");
    check_frames("int add(int a, int b) { return a + b; }");
    teardown();
}

TEST(codegen, static_functions_are_not_exported)
{
    setup();
    lacks_asm("static int f(void) { return 1; }", ".globl _f");
    has_asm("static int f(void) { return 1; }", "_f:");
    teardown();
}

TEST(codegen, calls_pass_arguments_in_registers)
{
    setup();
    has_asm("int f(int, int); int g(void) { return f(1, 2); }", "callq _f");
    has_asm("int f(int, int); int g(void) { return f(1, 2); }", "movq $1, %rdi");
    has_asm("int f(int, int); int g(void) { return f(1, 2); }", "movq $2, %rsi");
    has_asm("int f(double, double); int g(void) { return (int)f(1.0, 2.0); }", "movsd");
    has_asm("int f(double, double); int g(void) { return (int)f(1.0, 2.0); }", "%xmm0");
    /* the number of vector registers used is passed in %al for variadics */
    has_asm("int printf(const char *, ...); int g(void) { return printf(\"x\"); }",
            "movl $0, %eax");
    has_asm("int printf(const char *, ...); int g(void) { return printf(\"x\"); }",
            "callq _printf");
    /* stack arguments are written below %rsp */
    has_asm("int f(int, int, int, int, int, int, int, int);\n"
            "int g(void) { return f(1, 2, 3, 4, 5, 6, 7, 8); }",
            "subq $16, %rsp");
    has_asm("int f(int, int, int, int, int, int, int, int);\n"
            "int g(void) { return f(1, 2, 3, 4, 5, 6, 7, 8); }",
            "addq $16, %rsp");
    check_frames("int f(int, int, int, int, int, int, int, int);\n"
                 "int g(void) { return f(1, 2, 3, 4, 5, 6, 7, 8); }");
    teardown();
}

TEST(codegen, indirect_calls_and_function_pointers)
{
    setup();
    has_asm("int f(int x) { return x; }\n"
            "int g(int (*fp)(int), int v) { return fp(v); }",
            "callq *%r11");
    /* the callee is loaded into %r11 before the argument moves */
    has_asm("int f(int x) { return x; }\n"
            "int g(int (*fp)(int), int v) { return fp(v); }",
            ", %r11");
    teardown();
}

TEST(codegen, floating_point)
{
    setup();
    has_asm("double f(double a, double b) { return a * b; }", "mulsd");
    has_asm("float f(float a, float b) { return a + b; }", "addss");
    has_asm("double f(int a) { return a; }", "cvtsi2sd");
    has_asm("int f(double a) { return (int)a; }", "cvttsd2si");
    has_asm("int f(double a, double b) { return a < b; }", "ucomisd");
    has_asm("double f(void) { return 1.5; }", ".section __TEXT,__const");
    has_asm("double f(void) { return 1.5; }", ".quad");
    /* negation is 0 - x */
    has_asm("double f(double a) { return -a; }", "subsd");
    teardown();
}

TEST(codegen, integers)
{
    setup();
    has_asm("int f(int a, int b) { return a / b; }", "idivl");
    has_asm("unsigned f(unsigned a, unsigned b) { return a / b; }", "divl");
    has_asm("int f(int a, int b) { return a % b; }", "idivl");
    has_asm("long f(long a, long b) { return a / b; }", "idivq");
    has_asm("int f(int a, int b) { return a << b; }", "shll %cl");
    has_asm("int f(int a, int b) { return a >> b; }", "sarl %cl");
    has_asm("unsigned f(unsigned a, int b) { return a >> b; }", "shrl %cl");
    has_asm("long long f(long long a) { return a << 3; }", "shlq $3");
    has_asm("int f(long a) { return (int)a; }", "movl");
    has_asm("long f(int a) { return a; }", "movslq");
    has_asm("unsigned long f(unsigned a) { return a; }", "movl");
    has_asm("int f(char a) { return a; }", "movsbl");
    has_asm("int f(unsigned char a) { return a; }", "movzbl");
    has_asm("int f(short a) { return a; }", "movswl");
    has_asm("int f(unsigned short a) { return a; }", "movzwl");
    teardown();
}

TEST(codegen, aggregates)
{
    setup();
    /* a small aggregate is returned in %rax */
    has_asm("struct P { int x, y; };\nstruct P f(int a, int b) { struct P p; p.x = a; p.y = b; return p; }",
            ", %rax");
    /* a large aggregate is returned through a hidden pointer in %rdi */
    has_asm("struct Big { int a[8]; };\n"
            "struct Big f(int x) { struct Big b; b.a[0] = x; return b; }",
            "movq %rdi,");
    /* aggregate arguments in registers are assembled, not read past their end */
    has_asm("struct S { char a, b, c; };\nint f(struct S s) { return s.a + s.b + s.c; }",
            "movw %di,");
    has_asm("struct S { char a, b, c; };\nint f(struct S s) { return s.a + s.b + s.c; }",
            "shrq $16, %r10");
    /* struct copies go through memcpy when they are large */
    has_asm("struct Big { int a[8]; };\nvoid f(struct Big *d, struct Big *s) { *d = *s; }",
            "callq _memcpy");
    /* and inline moves when they are small */
    has_asm("struct P { int x, y; };\nvoid f(struct P *d, struct P *s) { *d = *s; }", "movq");
    teardown();
}

TEST(codegen, switch_uses_a_jump_table)
{
    setup();
    has_asm("int f(int x) { switch (x) { case 0: return 0; case 1: return 1; case 2: return 2;"
            " case 3: return 3; case 4: return 4; default: return -1; } }",
            "jmp *%rcx");
    has_asm("int f(int x) { switch (x) { case 0: return 0; case 1: return 1; case 2: return 2;"
            " case 3: return 3; case 4: return 4; default: return -1; } }",
            ".long .L");
    /* a sparse switch falls back to comparisons */
    has_asm("int f(int x) { switch (x) { case 1: return 1; case 1000: return 2;"
            " default: return 0; } }",
            "cmpl $1000");
    teardown();
}

TEST(codegen, data_and_bss)
{
    setup();
    has_asm("int g = 5;", ".section __DATA,__data");
    has_asm("int g = 5;", ".globl _g");
    has_asm("int g = 5;", "_g:");
    has_asm("int g = 5;", ".byte 5,0,0,0");
    has_asm("int t;", ".section __DATA,__bss");
    has_asm("int t;", ".zero 4");
    has_asm("static int s = 1;", ".section __DATA,__data");
    lacks_asm("static int s = 1;", ".globl _s");
    has_asm("const char *m = \"hi\";", ".section __TEXT,__cstring");
    has_asm("const int c = 3;", ".section __TEXT,__const");
    has_asm("int a[3] = {1,2,3};", ".byte 1,0,0,0,2,0,0,0,3,0,0,0");
    /* a pointer initializer becomes a relocation */
    has_asm("int x; int *p = &x;", ".quad _x");
    /* wide strings are not C strings */
    has_asm("const int *w = (const int *)L\"ab\";", ".section __TEXT,__const");
    teardown();
}

TEST(codegen, variadic_functions_save_their_registers)
{
    setup();
    has_asm("int f(int a, ...) { return a; }", "movq %rdi,");
    has_asm("int f(int a, ...) { return a; }", "testb %al, %al");
    has_asm("int f(int a, ...) { return a; }", "movaps %xmm0,");
    teardown();
}

TEST(codegen, callee_saved_registers_are_restored)
{
    setup();
    /* a value that is computed before a call and used after it needs a
       callee-saved register */
    char *text = asm_text_of(g_fe, "int g(int);\n"
                                   "int f(int a) { return (a + 1) * g(a); }");
    REQUIRE(text != NULL);
    bool saved = strstr(text, "movq %rbx,") || strstr(text, "movq %r12,") ||
                 strstr(text, "movq %r13,") || strstr(text, "movq %r14,") ||
                 strstr(text, "movq %r15,");
    CHECK(saved);
    /* and it is restored before the epilogue */
    CHECK(strstr(text, "(%rbp), %rbx") || strstr(text, "(%rbp), %r12") ||
          strstr(text, "(%rbp), %r13") || strstr(text, "(%rbp), %r14") ||
          strstr(text, "(%rbp), %r15"));
    free(text);
    teardown();
}

TEST(codegen, vla_and_alloca)
{
    setup();
    has_asm("int f(int n) { int v[n]; return v[0]; }", "subq %rax, %rsp");
    has_asm("int f(int n) { int v[n]; return v[0]; }", "andq");
    check_frames("int f(int n) { int v[n]; return v[0]; }");
    teardown();
}

TEST(codegen, labels_are_unique_across_functions)
{
    setup();
    char *text = asm_text_of(g_fe, "int a(void) { return 1; }\n"
                                   "int b(void) { return 2; }\n"
                                   "int c(void) { return 3; }");
    REQUIRE(text != NULL);
    /* count the definitions of .L0: it must appear exactly once */
    int count = 0;
    const char *p = text;
    while ((p = strstr(p, "\n.L0:")) != NULL) {
        count++;
        p += 5;
    }
    CHECK_EQ(count, 1);
    free(text);
    teardown();
}

void register_codegen_tests(TestRegistry *r)
{
    TEST_ADD(r, codegen, function_prologue_and_epilogue);
    TEST_ADD(r, codegen, static_functions_are_not_exported);
    TEST_ADD(r, codegen, calls_pass_arguments_in_registers);
    TEST_ADD(r, codegen, indirect_calls_and_function_pointers);
    TEST_ADD(r, codegen, floating_point);
    TEST_ADD(r, codegen, integers);
    TEST_ADD(r, codegen, aggregates);
    TEST_ADD(r, codegen, switch_uses_a_jump_table);
    TEST_ADD(r, codegen, data_and_bss);
    TEST_ADD(r, codegen, variadic_functions_save_their_registers);
    TEST_ADD(r, codegen, callee_saved_registers_are_restored);
    TEST_ADD(r, codegen, vla_and_alloca);
    TEST_ADD(r, codegen, labels_are_unique_across_functions);
}
