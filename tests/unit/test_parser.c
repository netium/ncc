#include "testlib/test.h"
#include "testlib/testutil.h"

#include <string.h>

/* Runs the front end and compares the whole AST dump. */
static void check_dump(FrontEnd *fe, const char *src, const char *expect)
{
    bool ok = front_end_run(fe, src);
    if (!ok)
        test_fail(__FILE__, __LINE__, "unexpected errors (%u) in: %s", fe->ctx->diag.n_errors,
                  src);
    char *dump = front_end_dump(fe);
    if (strcmp(dump, expect) != 0)
        test_fail(__FILE__, __LINE__, "AST mismatch for: %s\n--- actual ---\n%s--- expected ---\n%s",
                  src, dump, expect);
}

/* Runs the front end and checks that the dump contains a fragment. */
static void check_has(FrontEnd *fe, const char *src, const char *fragment)
{
    bool ok = front_end_run(fe, src);
    if (!ok)
        test_fail(__FILE__, __LINE__, "unexpected errors (%u) in: %s", fe->ctx->diag.n_errors,
                  src);
    char *dump = front_end_dump(fe);
    if (strstr(dump, fragment) == NULL)
        test_fail(__FILE__, __LINE__, "AST of `%s` lacks `%s`:\n%s", src, fragment, dump);
}

/* Runs the front end and counts occurrences of a fragment in the dump. */
static void check_count(FrontEnd *fe, const char *src, const char *fragment, int expect)
{
    bool ok = front_end_run(fe, src);
    if (!ok)
        test_fail(__FILE__, __LINE__, "unexpected errors (%u) in: %s", fe->ctx->diag.n_errors,
                  src);
    char *dump = front_end_dump(fe);
    int n = 0;
    size_t len = strlen(fragment);
    for (const char *q = dump; (q = strstr(q, fragment)) != NULL; q += len)
        n++;
    if (n != expect)
        test_fail(__FILE__, __LINE__, "`%s`: expected %d occurrences of `%s`, got %d\n%s", src,
                  expect, fragment, n, dump);
}

static void check_errors(FrontEnd *fe, const char *src, unsigned min_errors)
{
    front_end_run(fe, src);
    unsigned got = fe->ctx->diag.n_errors;
    if (got < min_errors)
        test_fail(__FILE__, __LINE__, "`%s`: expected at least %u errors, got %u", src,
                  min_errors, got);
}

TEST(parser, empty_translation_unit)
{
    FrontEnd *fe = front_end_new();
    check_dump(fe, "", "TranslationUnit\n");
    front_end_free(fe);
}

TEST(parser, simple_function)
{
    FrontEnd *fe = front_end_new();
    check_dump(fe, "int f(void) { return 1; }",
               "TranslationUnit\n"
               "  FuncDecl f type=int (void) sc=none external\n"
               "    CompoundStmt\n"
               "      ReturnStmt\n"
               "        IntLit 1 type=int const=1\n");
    front_end_free(fe);
}

TEST(parser, declarator_types)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "int *p;", "VarDecl p type=int *");
    check_has(fe, "int a[3];", "VarDecl a type=int [3]");
    check_has(fe, "int **pp;", "VarDecl pp type=int **");
    check_has(fe, "int (*fp)(int);", "VarDecl fp type=int (*)(int)");
    check_has(fe, "int *ap[3];", "VarDecl ap type=int *[3]");
    check_has(fe, "int (*pa)[3];", "VarDecl pa type=int (*)[3]");
    check_has(fe, "int (*fpp[2])(char);", "VarDecl fpp type=int (*[2])(char)");
    check_has(fe, "const char *volatile p;", "VarDecl p type=const char * volatile");
    check_has(fe, "int *const p;", "VarDecl p type=int * const");
    check_has(fe, "int f(void);", "FuncDecl f type=int (void)");
    check_has(fe, "int f();", "FuncDecl f type=int ()");
    check_has(fe, "int f(int, char);", "FuncDecl f type=int (int, char)");
    check_has(fe, "int f(int a, ...);", "FuncDecl f type=int (int, ...)");
    front_end_free(fe);
}

TEST(parser, declarator_errors)
{
    FrontEnd *fe = front_end_new();
    check_errors(fe, "int f(void)[3];", 1);
    check_errors(fe, "int f(void)(void);", 1);
    check_errors(fe, "int a[3](void);", 1);
    check_errors(fe, "int (void);", 1);
    front_end_free(fe);
}

TEST(parser, parameter_adjustment)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "void f(int a[3]);", "FuncDecl f type=void (int *)");
    check_has(fe, "void f(int a[]);", "FuncDecl f type=void (int *)");
    check_has(fe, "void f(int (*g)(void));", "FuncDecl f type=void (int (*)(void))");
    check_has(fe, "void f(int a[static 3]);", "FuncDecl f type=void (int *)");
    check_has(fe, "void f(int a[const 3]);", "FuncDecl f type=void (int * const)");
    check_has(fe, "void f(int a[3][4]);", "FuncDecl f type=void (int (*)[4])");
    front_end_free(fe);
}

TEST(parser, typedef_disambiguation)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "typedef int T; T x;", "VarDecl x type=int");
    /* Declaring an object with the name of a typedef in the same scope is
       a constraint violation. */
    check_errors(fe, "typedef int T; T T;", 1);
    check_has(fe, "typedef int T; T *p;", "VarDecl p type=int *");
    check_errors(fe, "typedef int T; int T;", 1);
    check_has(fe, "typedef int T; int f(void) { return (T)0; }", "Cast type=int");
    front_end_free(fe);
}

TEST(parser, expression_precedence)
{
    FrontEnd *fe = front_end_new();
    check_dump(fe, "int f(void) { return 1 + 2 * 3; }",
               "TranslationUnit\n"
               "  FuncDecl f type=int (void) sc=none external\n"
               "    CompoundStmt\n"
               "      ReturnStmt\n"
               "        Binary + type=int\n"
               "          IntLit 1 type=int const=1\n"
               "          Binary * type=int\n"
               "            IntLit 2 type=int const=2\n"
               "            IntLit 3 type=int const=3\n");
    check_count(fe, "int a, b, c; int f(void) { return a = b = c; }", "Assign = type=int", 2);
    check_count(fe, "int a, b, c, d; int f(void) { return a ? b : c ? d : a; }", "Cond type=int",
                2);
    check_has(fe, "int a, b, c; int f(void) { return (a + b) * c; }", "Paren type=int");
    check_has(fe, "int a, b; int f(void) { return a << b + 1; }", "Binary << type=int");
    check_has(fe, "int a, b, c; int f(void) { return a && b || c; }", "Binary || type=int");
    check_count(fe, "int a, b, c; int f(void) { return a && b || c; }", "Binary && type=int", 1);
    front_end_free(fe);
}

TEST(parser, unary_and_postfix)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "int a; int f(void) { return -a; }", "Unary -");
    check_has(fe, "int a; int f(void) { return !a; }", "Unary !");
    check_has(fe, "int a; int f(void) { return ~a; }", "Unary ~");
    check_has(fe, "int a; int f(void) { return a++; }", "Postfix ++");
    check_has(fe, "int a; int f(void) { return ++a; }", "Postfix prefix ++");
    check_has(fe, "int a; int f(void) { return a--; }", "Postfix --");
    check_has(fe, "int *p; int f(void) { return *p; }", "Deref");
    check_has(fe, "int a; int *f(void) { return &a; }", "AddrOf");
    check_has(fe, "int f(void) { return sizeof(int); }", "Sizeof");
    check_has(fe, "int a; int f(void) { return sizeof a; }", "Sizeof");
    check_has(fe, "int f(int); int g(void) { return f(1); }", "Call");
    check_has(fe, "struct S { int x; }; int f(struct S *p) { return p->x; }",
              "Member x arrow");
    check_has(fe, "struct S { int x; }; int f(struct S s) { return s.x; }", "Member x");
    front_end_free(fe);
}

TEST(parser, casts_and_compound_literals)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "int a; double f(void) { return (double)a; }", "Cast type=double");
    check_has(fe, "int a; int f(void) { return (a); }", "Paren");
    check_has(fe, "typedef int T; int a; int f(void) { return (T)a; }", "Cast");
    check_has(fe, "int f(void) { return (int){1}; }", "CompoundLit");
    check_has(fe, "struct S { int x; }; struct S f(void) { return (struct S){1}; }",
              "CompoundLit");
    /* sizeof of a parenthesised type followed by an expression. */
    check_has(fe, "int f(void) { return sizeof(int) + 1; }",
              "Binary + type=unsigned long");
    front_end_free(fe);
}

TEST(parser, statements)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "int f(int a) { if (a) a = 1; else a = 2; }", "IfStmt");
    check_has(fe, "int f(int a) { while (a) a--; }", "WhileStmt");
    check_has(fe, "int f(int a) { do a--; while (a); }", "DoStmt");
    check_has(fe, "int f(void) { for (int i = 0; i < 3; i++) ; }", "ForStmt");
    check_has(fe, "int f(void) { for (;;) break; }", "BreakStmt");
    check_has(fe, "int f(int a) { switch (a) { case 1: break; default: break; } }",
              "SwitchStmt");
    check_has(fe, "int f(int a) { switch (a) { case 1: break; } }", "CaseStmt 1");
    check_has(fe, "int f(void) { goto done; done: return 0; }", "Label done");
    check_has(fe, "int f(void) { goto done; done: return 0; }", "Goto done");
    check_has(fe, "int f(void) { ; }", "NullStmt");
    check_has(fe, "int f(void) { { int x; } }", "CompoundStmt");
    check_has(fe, "int f(void) { while (1) { continue; } }", "ContinueStmt");
    front_end_free(fe);
}

TEST(parser, labels_and_declarations)
{
    FrontEnd *fe = front_end_new();
    /* A typedef name followed by ':' is a label, not a declaration. */
    check_has(fe, "typedef int T; void f(void) { T: ; }", "Label T");
    check_has(fe, "void f(void) { int x; x: x = 1; }", "Label x");
    /* Mixed declarations and statements. */
    check_has(fe, "void f(void) { int a = 1; a++; int b = a; b++; }", "DeclStmt");
    front_end_free(fe);
}

TEST(parser, struct_and_union)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "struct S { int a; char b; };", "RecordDecl struct S size=8 align=4");
    check_has(fe, "struct S { int a; char b; };", "Field a type=int offset=0");
    check_has(fe, "struct S { int a; char b; };", "Field b type=char offset=4");
    front_end_run(fe, "struct S { int a; char b; } s;");
    Decl *d = front_end_decl(fe, "s");
    REQUIRE(d != NULL);
    CHECK_EQ(ty_size(d->type), 8);
    CHECK_STR_EQ(d->type->rec->tag, "S");

    check_has(fe, "struct S { int a : 3; unsigned b : 5; };", "Field a type=int offset=0 bits=0+3");
    check_has(fe, "union U { int i; float f; };", "RecordDecl union U size=4 align=4");
    check_has(fe, "struct S { int n; char data[]; };", "flexible");
    check_has(fe, "struct S; struct S *p;", "VarDecl p type=struct S *");
    front_end_free(fe);
}

TEST(parser, enums)
{
    FrontEnd *fe = front_end_new();
    check_dump(fe, "enum E { A, B = 5, C, };",
               "TranslationUnit\n"
               "  EnumDecl E\n"
               "    Enumerator A = 0\n"
               "    Enumerator B = 5\n"
               "    Enumerator C = 6\n"
               "  EnumConst A type=enum E sc=none\n"
               "  EnumConst B type=enum E sc=none\n"
               "    InitExpr\n"
               "      IntLit 5 type=int const=5\n"
               "  EnumConst C type=enum E sc=none\n");
    front_end_run(fe, "enum E { A, B = 5, C }; int x = C;");
    Decl *a = front_end_decl(fe, "A");
    Decl *b = front_end_decl(fe, "B");
    Decl *c = front_end_decl(fe, "C");
    REQUIRE(a && b && c);
    CHECK_EQ(a->enum_value, 0);
    CHECK_EQ(b->enum_value, 5);
    CHECK_EQ(c->enum_value, 6);
    front_end_free(fe);
}

TEST(parser, initializers)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "int a = 1;", "InitExpr");
    check_has(fe, "int a[3] = {1, 2, 3};", "InitList");
    check_has(fe, "int a[3] = {[2] = 1, [0] = 2};", "Item [2]");
    check_has(fe, "struct S { int x, y; }; struct S s = {.y = 1, .x = 2};", "Item .y");
    check_has(fe, "char s[] = \"abc\";", "InitString len=4");
    check_has(fe, "int a[] = {1, 2, 3};", "VarDecl a type=int [3]");
    check_has(fe, "int a[5] = {1};", "VarDecl a type=int [5]");
    check_has(fe, "struct S { int x; struct T { int y; } t; }; struct S s = {1, {2}};",
              "InitList");
    check_has(fe, "struct S { int x; struct T { int y; } t; }; struct S s = {1, 2};",
              "InitList");
    front_end_free(fe);
}

TEST(parser, scopes_and_shadowing)
{
    FrontEnd *fe = front_end_new();
    /* A block-scope declaration shadows a file-scope one. */
    check_has(fe, "int x; void f(void) { int x; x = 1; }", "VarDecl x type=int sc=none");
    /* A struct tag declared in an inner scope shadows the outer one. */
    front_end_run(fe, "struct S { int a; }; void f(void) { struct S { char b; }; }");
    CHECK(fe->ctx->diag.n_errors == 0);
    /* A function parameter shadows a file-scope declaration. */
    check_has(fe, "int x; void f(int x) { x = 1; }", "ParamDecl x type=int");
    front_end_free(fe);
}

TEST(parser, storage_classes_and_linkage)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "static int x;", "sc=static tentative internal");
    check_has(fe, "extern int x;", "sc=extern external");
    check_has(fe, "int x;", "sc=none tentative external");
    check_has(fe, "static int f(void) { return 0; }", "sc=static internal");
    check_has(fe, "inline int f(void) { return 0; }", "inline");
    check_has(fe, "void f(void) { register int x; }", "sc=register");
    check_has(fe, "void f(void) { auto int x; }", "sc=auto");
    front_end_free(fe);
}

TEST(parser, function_definitions)
{
    FrontEnd *fe = front_end_new();
    check_has(fe, "int f(int a, int b) { return a + b; }", "ParamDecl a");
    check_has(fe, "int f(int a, int b) { return a + b; }", "ParamDecl b");
    /* __func__ is declared implicitly. */
    front_end_run(fe, "const char *f(void) { return __func__; }");
    CHECK_EQ(fe->ctx->diag.n_errors, 0);
    /* A later definition merges with an earlier prototype. */
    front_end_run(fe, "int f(int); int g(void) { return f(1); } int f(int x) { return x; }");
    CHECK_EQ(fe->ctx->diag.n_errors, 0);
    CHECK_EQ(fe->ctx->diag.n_errors, 0);
    Decl *d = front_end_decl(fe, "f");
    REQUIRE(d != NULL);
    CHECK(d->has_body);
    front_end_free(fe);
}

TEST(parser, syntax_errors)
{
    FrontEnd *fe = front_end_new();
    check_errors(fe, "int", 1);
    check_errors(fe, "int f(void) { return 1 }", 1);
    check_errors(fe, "int f(void) { 1 + ; }", 1);
    check_errors(fe, "struct S { };", 1);
    check_errors(fe, "int f(void) { if (1) }", 1);
    check_errors(fe, "void f(void) { break; }", 1);
    check_errors(fe, "void f(void) { continue; }", 1);
    check_errors(fe, "void f(void) { case 1: ; }", 1);
    check_errors(fe, "void f(void) { default: ; }", 1);
    check_errors(fe, "int f(void) { a: a: ; }", 1);
    check_errors(fe, "void f(void) { goto nowhere; }", 1);
    check_errors(fe, "int f(int a, int a) { return a; }", 1);
    check_errors(fe, "struct S { int a; int a; };", 1);
    check_errors(fe, "int f(void) { switch (1) { case 1: ; default: ; default: ; } }", 1);
    check_errors(fe, "int a = ;", 1);
    check_errors(fe, "static;", 1);
    check_errors(fe, "int f(void) { int x = 1; int x = 2; }", 1);
    front_end_free(fe);
}

TEST(parser, error_recovery_continues)
{
    FrontEnd *fe = front_end_new();
    /* Two independent errors are both reported. */
    front_end_run(fe, "int f(void) { return 1 } int g(void) { return 2 }");
    CHECK(fe->ctx->diag.n_errors >= 2);
    front_end_free(fe);
}

TEST(parser, builtin_va_list)
{
    FrontEnd *fe = front_end_new();
    front_end_run(fe, "typedef __builtin_va_list my_va;");
    CHECK_EQ(fe->ctx->diag.n_errors, 0);
    check_has(fe, "void f(int a, ...) { __builtin_va_list ap; __builtin_va_start(ap, a); }",
              "Builtin va_start");
    check_has(fe, "void f(int a, ...) { __builtin_va_list ap; __builtin_va_start(ap, a); "
                  "int x = __builtin_va_arg(ap, int); }",
              "Builtin va_arg");
    front_end_free(fe);
}

void register_parser_tests(TestRegistry *r)
{
    TEST_ADD(r, parser, empty_translation_unit);
    TEST_ADD(r, parser, simple_function);
    TEST_ADD(r, parser, declarator_types);
    TEST_ADD(r, parser, declarator_errors);
    TEST_ADD(r, parser, parameter_adjustment);
    TEST_ADD(r, parser, typedef_disambiguation);
    TEST_ADD(r, parser, expression_precedence);
    TEST_ADD(r, parser, unary_and_postfix);
    TEST_ADD(r, parser, casts_and_compound_literals);
    TEST_ADD(r, parser, statements);
    TEST_ADD(r, parser, labels_and_declarations);
    TEST_ADD(r, parser, struct_and_union);
    TEST_ADD(r, parser, enums);
    TEST_ADD(r, parser, initializers);
    TEST_ADD(r, parser, scopes_and_shadowing);
    TEST_ADD(r, parser, storage_classes_and_linkage);
    TEST_ADD(r, parser, function_definitions);
    TEST_ADD(r, parser, syntax_errors);
    TEST_ADD(r, parser, error_recovery_continues);
    TEST_ADD(r, parser, builtin_va_list);
}
