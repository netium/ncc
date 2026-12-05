#include "testlib/test.h"
#include "testlib/testutil.h"

#include <string.h>

static void has(FrontEnd *fe, const char *src, const char *fragment)
{
    bool ok = front_end_run(fe, src);
    if (!ok)
        test_fail(__FILE__, __LINE__, "unexpected errors (%u) in: %s", fe->ctx->diag.n_errors,
                  src);
    char *dump = front_end_dump(fe);
    if (strstr(dump, fragment) == NULL)
        test_fail(__FILE__, __LINE__, "AST of `%s` lacks `%s`:\n%s", src, fragment, dump);
}

static void errs(FrontEnd *fe, const char *src, unsigned min_errors)
{
    front_end_run(fe, src);
    if (fe->ctx->diag.n_errors < min_errors)
        test_fail(__FILE__, __LINE__, "`%s`: expected at least %u errors, got %u", src,
                  min_errors, fe->ctx->diag.n_errors);
}

static void warns(FrontEnd *fe, const char *src, unsigned min_warnings)
{
    fe->ctx->diag.wall = true;
    front_end_run(fe, src);
    fe->ctx->diag.wall = false;
    if (fe->ctx->diag.n_warnings < min_warnings)
        test_fail(__FILE__, __LINE__, "`%s`: expected at least %u warnings, got %u", src,
                  min_warnings, fe->ctx->diag.n_warnings);
}

/* The constant value of the first write of a file-scope initializer. */
static ConstVal *first_cv(FrontEnd *fe, const char *src, const char *name)
{
    front_end_run(fe, src);
    Decl *d = front_end_decl(fe, name);
    if (!d || !d->cg)
        return NULL;
    InitPlan *plan = (InitPlan *)d->cg;
    if (vec_len(&plan->writes) == 0)
        return NULL;
    InitWrite *w = &vec_get(&plan->writes, InitWrite, 0);
    return w->is_const ? &w->cv : NULL;
}

TEST(sema, integer_promotions)
{
    FrontEnd *fe = front_end_new();
    has(fe, "char c; int f(void) { return c + c; }", "Binary + type=int");
    has(fe, "short s; int f(void) { return s * s; }", "Binary * type=int");
    has(fe, "unsigned char u; int f(void) { return u + u; }", "Implicit int-promote type=int");
    has(fe, "int i; int f(void) { return -i; }", "Unary - type=int");
    has(fe, "int i; int f(void) { return ~i; }", "Unary ~ type=int");
    has(fe, "int i; int f(void) { return !i; }", "Unary ! type=int");
    front_end_free(fe);
}

TEST(sema, usual_arithmetic_conversions)
{
    FrontEnd *fe = front_end_new();
    has(fe, "int i; long l; long f(void) { return i + l; }", "Binary + type=long");
    has(fe, "int i; unsigned u; unsigned f(void) { return i + u; }", "Binary + type=unsigned int");
    has(fe, "long l; unsigned u; long f(void) { return l + u; }", "Binary + type=long");
    has(fe, "long long ll; unsigned long ul; unsigned long long f(void) { return ll + ul; }",
         "Binary + type=unsigned long long");
    has(fe, "float f; int i; float g(void) { return f + i; }", "Binary + type=float");
    has(fe, "double d; float f; double g(void) { return d + f; }", "Binary + type=double");
    has(fe, "long double ld; double d; long double g(void) { return ld + d; }",
         "Binary + type=long double");
    has(fe, "int i; unsigned u; int f(void) { return i < u; }", "Binary < type=int");
    front_end_free(fe);
}

TEST(sema, decay)
{
    FrontEnd *fe = front_end_new();
    has(fe, "int a[3]; int *f(void) { return a; }", "Implicit array-decay type=int *");
    has(fe, "int f(void); int (*g(void))(void) { return f; }", "Implicit func-decay");
    has(fe, "int a[3]; int f(void) { return sizeof a; }", "Sizeof");
    has(fe, "int a[3]; int *f(void) { return &a[1]; }", "Binary + type=int *");
    front_end_free(fe);
}

TEST(sema, assignment_conversions)
{
    FrontEnd *fe = front_end_new();
    has(fe, "double d; int i; void f(void) { d = i; }", "Implicit assign type=double");
    has(fe, "int *p; void *v; void f(void) { p = v; }", "Implicit ptr-conv type=int *");
    has(fe, "int *p; void f(void) { p = 0; }", "Implicit ptr-conv type=int *");
    has(fe, "char c; int i; void f(void) { c = i; }", "Implicit assign type=char");
    has(fe, "_Bool b; int i; void f(void) { b = i; }", "Implicit to-bool type=_Bool");
    errs(fe, "int *p; double d; void f(void) { p = d; }", 1);
    errs(fe, "int *p; int i; void f(void) { p = i; }", 1);
    errs(fe, "int i; int *p; void f(void) { i = p; }", 1);
    errs(fe, "int *p; char *q; void f(void) { p = q; }", 1);
    errs(fe, "const int *cp; int *p; void f(void) { p = cp; }", 1);
    front_end_free(fe);
}

TEST(sema, pointer_arithmetic)
{
    FrontEnd *fe = front_end_new();
    has(fe, "int *p; int *f(void) { return p + 1; }", "Binary + type=int *");
    has(fe, "int *p; int *f(void) { return 1 + p; }", "Binary + type=int *");
    has(fe, "int *p, *q; long f(void) { return p - q; }", "Binary - type=long");
    has(fe, "int *p; int *f(void) { return p - 1; }", "Binary - type=int *");
    has(fe, "int *p, *q; int f(void) { return p < q; }", "Binary < type=int");
    errs(fe, "void *v; void *f(void) { return v + 1; }", 1);
    errs(fe, "struct S; struct S *p, *q; long f(void) { return p - q; }", 1);
    errs(fe, "int *p; double *q; long f(void) { return p - q; }", 1);
    errs(fe, "int i; int f(void) { return i + i; } ", 0);
    front_end_free(fe);
}

TEST(sema, sizeof_values)
{
    FrontEnd *fe = front_end_new();
    ConstVal *cv = first_cv(fe, "unsigned long x = sizeof(int);", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 4);
    cv = first_cv(fe, "unsigned long x = sizeof(char);", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 1);
    cv = first_cv(fe, "unsigned long x = sizeof(long double);", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 8);
    cv = first_cv(fe, "struct S { int a; char b; }; unsigned long x = sizeof(struct S);", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 8);
    cv = first_cv(fe, "unsigned long x = sizeof(int[3]);", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 12);
    errs(fe, "unsigned long x = sizeof(void);", 1);
    errs(fe, "int f(void); unsigned long x = sizeof(f);", 1);
    errs(fe, "struct S; unsigned long x = sizeof(struct S);", 1);
    front_end_free(fe);
}

TEST(sema, constant_folding)
{
    FrontEnd *fe = front_end_new();
    ConstVal *cv = first_cv(fe, "int x = 1 + 2 * 3;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 7);
    cv = first_cv(fe, "int x = (1 << 4) - 1;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 15);
    cv = first_cv(fe, "int x = 7 / 2;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 3);
    cv = first_cv(fe, "int x = -7 % 3;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ((int64_t)cv->v.i.bits, -1);
    cv = first_cv(fe, "int x = 1 ? 2 : 3;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 2);
    cv = first_cv(fe, "unsigned x = -1;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 4294967295u);
    cv = first_cv(fe, "double d = 1.5 * 2;", "d");
    REQUIRE(cv && cv->kind == CV_FLOAT);
    CHECK(cv->v.f == 3.0);
    cv = first_cv(fe, "int x = 'a';", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 97);
    errs(fe, "int x = 2147483647 + 1;", 1);
    errs(fe, "int x = 1 / 0;", 1);
    errs(fe, "int x = 1 % 0;", 1);
    errs(fe, "int y; int x = y;", 1);
    front_end_free(fe);
}

TEST(sema, address_constants)
{
    FrontEnd *fe = front_end_new();
    ConstVal *cv = first_cv(fe, "int y; int *p = &y;", "p");
    REQUIRE(cv && cv->kind == CV_ADDR);
    CHECK_STR_EQ(cv->v.addr.sym, "y");
    CHECK_EQ(cv->v.addr.off, 0);

    cv = first_cv(fe, "int a[4]; int *p = &a[2];", "p");
    REQUIRE(cv && cv->kind == CV_ADDR);
    CHECK_STR_EQ(cv->v.addr.sym, "a");
    CHECK_EQ(cv->v.addr.off, 8);

    cv = first_cv(fe, "struct S { int a; int b; }; int *p = &((struct S *)0)->b;", "p");
    REQUIRE(cv && cv->kind == CV_ADDR);
    CHECK(cv->v.addr.sym == NULL);
    CHECK_EQ(cv->v.addr.off, 4);

    cv = first_cv(fe, "struct S { int a; int b; }; long x = (long)&((struct S *)0)->b;", "x");
    REQUIRE(cv && cv->kind == CV_INT);
    CHECK_EQ(cv->v.i.bits, 4);

    cv = first_cv(fe, "char *s = \"abc\";", "s");
    REQUIRE(cv && cv->kind == CV_ADDR);
    CHECK(cv->v.addr.sym != NULL);

    cv = first_cv(fe, "int f(void); int (*p)(void) = f;", "p");
    REQUIRE(cv && cv->kind == CV_ADDR);
    CHECK_STR_EQ(cv->v.addr.sym, "f");

    errs(fe, "int f(void) { int y; int *p = &y; }", 0); /* automatic: not a constant */
    front_end_free(fe);
}

TEST(sema, array_sizes_and_bitfields)
{
    FrontEnd *fe = front_end_new();
    has(fe, "int a[3 + 4];", "VarDecl a type=int [7]");
    has(fe, "enum { N = 4 }; int a[N];", "VarDecl a type=int [4]");
    has(fe, "struct S { int a : 3; unsigned b : 5; };", "bits=0+3");
    has(fe, "struct S { int a : 3; unsigned b : 5; };", "bits=3+5");
    errs(fe, "int a[0];", 1);
    errs(fe, "int a[-1];", 1);
    errs(fe, "int n; int a[n];", 0); /* a VLA at file scope is an error, see below */
    errs(fe, "struct S { int a : 40; };", 1);
    errs(fe, "struct S { int a : 0; };", 1);
    errs(fe, "struct S { float f : 3; };", 1);
    errs(fe, "int n; struct S { int a : n; };", 1);
    front_end_free(fe);
}

TEST(sema, initializer_offsets)
{
    FrontEnd *fe = front_end_new();
    front_end_run(fe, "struct S { int a; char b; int c[2]; }; struct S s = {1, 'x', {2, 3}};");
    Decl *d = front_end_decl(fe, "s");
    REQUIRE(d && d->cg);
    InitPlan *plan = (InitPlan *)d->cg;
    REQUIRE(vec_len(&plan->writes) == 4);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 0).offset, 0);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 1).offset, 4);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 2).offset, 8);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 3).offset, 12);
    CHECK(plan->needs_zero);

    /* Designated initializers choose their own offsets. */
    front_end_run(fe, "struct S { int a; int b; int c; }; struct S s = {.c = 3, .a = 1};");
    d = front_end_decl(fe, "s");
    REQUIRE(d && d->cg);
    plan = (InitPlan *)d->cg;
    REQUIRE(vec_len(&plan->writes) == 2);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 0).offset, 8);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 1).offset, 0);

    /* Brace elision. */
    front_end_run(fe, "struct T { int x; int y; }; struct S { int a; struct T t; }; "
                      "struct S s = {1, 2, 3};");
    d = front_end_decl(fe, "s");
    REQUIRE(d && d->cg);
    plan = (InitPlan *)d->cg;
    REQUIRE(vec_len(&plan->writes) == 3);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 1).offset, 4);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 2).offset, 8);

    /* Array designators. */
    front_end_run(fe, "int a[5] = {[4] = 1, [1] = 2};");
    d = front_end_decl(fe, "a");
    REQUIRE(d && d->cg);
    plan = (InitPlan *)d->cg;
    REQUIRE(vec_len(&plan->writes) == 2);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 0).offset, 16);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 1).offset, 4);
    front_end_free(fe);
}

TEST(sema, initializer_strings_and_errors)
{
    FrontEnd *fe = front_end_new();
    front_end_run(fe, "char s[] = \"abc\";");
    Decl *d = front_end_decl(fe, "s");
    REQUIRE(d != NULL);
    CHECK_EQ(d->type->len, 4);
    REQUIRE(d->cg);
    InitPlan *plan = (InitPlan *)d->cg;
    REQUIRE(vec_len(&plan->writes) == 1);
    CHECK_EQ(vec_get(&plan->writes, InitWrite, 0).kind, IW_STRING);

    front_end_run(fe, "char s[3] = \"abc\";"); /* no room for the null: allowed */
    CHECK_EQ(fe->ctx->diag.n_errors, 0);
    errs(fe, "char s[2] = \"abc\";", 1);
    errs(fe, "int a[2] = {1, 2, 3};", 1);
    errs(fe, "struct S { int a; }; struct S s = {1, 2};", 1);
    errs(fe, "int x = {1, 2};", 1);
    errs(fe, "int y; int x = y;", 1);
    errs(fe, "int *p = 1;", 1);
    front_end_free(fe);
}

TEST(sema, constraint_errors)
{
    FrontEnd *fe = front_end_new();
    errs(fe, "int f(void) { return undeclared; }", 1);
    errs(fe, "int f(void) { return nosuchfunc(1); }", 1);
    errs(fe, "int g(int); int f(void) { return g(1, 2); }", 1);
    errs(fe, "int g(int); int f(void) { return g(); }", 1);
    errs(fe, "int f(void) { 1 = 2; }", 1);
    errs(fe, "const int c = 1; int f(void) { c = 2; }", 1);
    errs(fe, "struct S { int a; }; int f(struct S s) { return s.b; }", 1);
    errs(fe, "int f(void) { int i; return i.x; }", 1);
    errs(fe, "int f(int i) { return *i; }", 1);
    errs(fe, "int f(int i) { return i[0]; }", 1);
    errs(fe, "void g(void) { return 1; }", 1);
    errs(fe, "int g(void) { return; }", 1);
    errs(fe, "int f(void) { switch (1) { case 1: ; case 1: ; } }", 1);
    errs(fe, "int f(void) { switch (1) { case 1: ; case 2: ; } }", 0);
    errs(fe, "int f(double d) { switch (d) { case 1: ; } }", 1);
    errs(fe, "int f(void) { int a[2]; a = a; }", 1);
    errs(fe, "struct S { int a; }; struct S f(void) { struct S s; s = 1; }", 1);
    errs(fe, "int f(void) { return 1 + (void)0; }", 1);
    errs(fe, "int f(void) { struct S { int a; } s; return s; }", 1);
    front_end_free(fe);
}

TEST(sema, vla)
{
    FrontEnd *fe = front_end_new();
    has(fe, "void f(int n) { int a[n]; }", "VarDecl a type=int [*]");
    has(fe, "void f(int n) { int a[n]; unsigned long s = sizeof a; }", "Sizeof");
    has(fe, "void f(int n, int m) { int a[n][m]; }", "VarDecl a type=int [*][*]");
    has(fe, "void f(int n, int a[n]) { }", "FuncDecl f type=void (int, int *)");
    has(fe, "void f(int n, int a[n][3]) { }", "FuncDecl f type=void (int, int (*)[3])");
    errs(fe, "int n; int a[n];", 1);                  /* static storage duration */
    errs(fe, "void f(int n) { static int a[n]; }", 1);
    errs(fe, "void f(int n) { int a[n] = {1}; }", 1);
    errs(fe, "void f(int n) { extern int a[n]; }", 1);
    errs(fe, "void f(int n) { struct S { int a[n]; }; }", 1);
    errs(fe, "void f(int n) { int a[n]; goto in; in: ; }", 0);
    errs(fe, "void f(int n) { goto in; { int a[n]; in: ; } }", 1);
    front_end_free(fe);
}

TEST(sema, inline_and_linkage)
{
    FrontEnd *fe = front_end_new();
    front_end_run(fe, "inline int f(void) { return 1; }");
    Decl *d = front_end_decl(fe, "f");
    REQUIRE(d != NULL);
    CHECK(d->all_inline);
    CHECK(!d->saw_extern);

    front_end_run(fe, "extern inline int f(void) { return 1; }");
    d = front_end_decl(fe, "f");
    REQUIRE(d != NULL);
    CHECK(!d->all_inline);
    CHECK(d->saw_extern);

    front_end_run(fe, "int f(void); inline int f(void) { return 1; }");
    d = front_end_decl(fe, "f");
    REQUIRE(d != NULL);
    CHECK(!d->all_inline);
    CHECK(d->saw_non_inline);

    front_end_run(fe, "static int f(void) { return 1; }");
    d = front_end_decl(fe, "f");
    REQUIRE(d != NULL);
    CHECK(d->linkage == LK_INTERNAL);

    front_end_run(fe, "int f(void) { return 1; }");
    d = front_end_decl(fe, "f");
    REQUIRE(d != NULL);
    CHECK(d->linkage == LK_EXTERNAL);
    front_end_free(fe);
}

TEST(sema, tentative_definitions)
{
    FrontEnd *fe = front_end_new();
    front_end_run(fe, "int x; int x; int x = 1;");
    Decl *d = front_end_decl(fe, "x");
    REQUIRE(d != NULL);
    CHECK(!d->is_tentative);
    CHECK(d->is_definition);
    errs(fe, "int x = 1; int x = 2;", 1);
    errs(fe, "int f(void) { return 1; } int f(void) { return 2; }", 1);
    front_end_free(fe);
}

TEST(sema, warnings)
{
    FrontEnd *fe = front_end_new();
    warns(fe, "int f(void) { int unused; return 0; }", 1);
    warns(fe, "static int f(void) { return 0; }", 1);
    warns(fe, "int f(void) { }", 1);
    warns(fe, "int f(int a) { return 0; }", 0);
    warns(fe, "int i; unsigned u; int f(void) { return i < u; }", 1);
    warns(fe, "int f(void) { return 0; }", 0);
    front_end_free(fe);
}

TEST(sema, compound_literals)
{
    FrontEnd *fe = front_end_new();
    has(fe, "int f(void) { return (int){1}; }", "CompoundLit");
    has(fe, "struct S { int a; }; int f(void) { struct S s = (struct S){1}; return s.a; }",
         "CompoundLit");
    /* At file scope a compound literal has static storage duration. */
    front_end_run(fe, "int *p = (int[]){1, 2, 3};");
    CHECK_EQ(fe->ctx->diag.n_errors, 0);
    front_end_free(fe);
}

void register_sema_tests(TestRegistry *r)
{
    TEST_ADD(r, sema, integer_promotions);
    TEST_ADD(r, sema, usual_arithmetic_conversions);
    TEST_ADD(r, sema, decay);
    TEST_ADD(r, sema, assignment_conversions);
    TEST_ADD(r, sema, pointer_arithmetic);
    TEST_ADD(r, sema, sizeof_values);
    TEST_ADD(r, sema, constant_folding);
    TEST_ADD(r, sema, address_constants);
    TEST_ADD(r, sema, array_sizes_and_bitfields);
    TEST_ADD(r, sema, initializer_offsets);
    TEST_ADD(r, sema, initializer_strings_and_errors);
    TEST_ADD(r, sema, constraint_errors);
    TEST_ADD(r, sema, vla);
    TEST_ADD(r, sema, inline_and_linkage);
    TEST_ADD(r, sema, tentative_definitions);
    TEST_ADD(r, sema, warnings);
    TEST_ADD(r, sema, compound_literals);
}
