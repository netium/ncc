#include "testlib/test.h"
#include "testlib/testutil.h"

#include "cpp/cpp.h"
#include "ctx.h"

#define PP(text, expect) CHECK_STR_EQ(pp_text(ctx, (text), NULL), (expect))

TEST(cpp_macro, object_like)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define A 1\nA", "1");
    PP("#define A 1\n#define B A\nB", "1");
    PP("#define E\nx E y", "x y");
    PP("#define A 1 2 3\nA", "1 2 3");
    ctx_destroy(ctx);
}

TEST(cpp_macro, object_like_is_rescanned)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define A B\n#define B 42\nA", "42");
    PP("#define f(x) x + 1\n#define g f\ng(2)", "2 + 1");
    ctx_destroy(ctx);
}

TEST(cpp_macro, function_like)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define ADD(a,b) ((a)+(b))\nADD(1,2)", "( ( 1 ) + ( 2 ) )");
    PP("#define F() 7\nF()", "7");
    PP("#define F(x) [x]\nF(1)", "[ 1 ]");
    PP("#define F(x) [x]\nF()", "[ ]");
    PP("#define F(x,y) x y\nF(a,b)", "a b");
    ctx_destroy(ctx);
}

TEST(cpp_macro, function_like_needs_a_paren)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define F(x) [x]\nF", "F");
    PP("#define F(x) [x]\nF (1)", "[ 1 ]");
    PP("#define F(x) [x]\nF + (1)", "F + ( 1 )");
    ctx_destroy(ctx);
}

TEST(cpp_macro, invocation_may_span_lines)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define F(x) [x]\nF(\n1\n)", "[ 1 ]");
    PP("#define F(a,b) a b\nF(1,\n2)", "1 2");
    ctx_destroy(ctx);
}

TEST(cpp_macro, nested_invocations)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define ID(x) x\nID(ID(1))", "1");
    PP("#define ID(x) x\nID(ID(ID(ID(2))))", "2");
    PP("#define F(a,b) a+b\nF(F(1,2),F(3,4))", "1 + 2 + 3 + 4");
    ctx_destroy(ctx);
}

TEST(cpp_macro, arguments_are_fully_expanded)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define F(x) [x]\n#define G 1\nF(G)", "[ 1 ]");
    PP("#define F(x) x x\n#define G 1\nF(G)", "1 1");
    PP("#define F(x) x\n#define G(x) x\nF(G(7))", "7");
    ctx_destroy(ctx);
}

TEST(cpp_macro, stringize)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define S(x) #x\nS(a)", "\"a\"");
    PP("#define S(x) #x\nS(a b)", "\"a b\"");
    PP("#define S(x) #x\nS(  a   b  )", "\"a b\"");
    PP("#define S(x) #x\nS()", "\"\"");
    PP("#define S(x) #x\nS(1 + 2)", "\"1 + 2\"");
    PP("#define S(x) #x\nS(\"q\")", "\"\\\"q\\\"\"");
    PP("#define S(x) #x\nS('c')", "\"'c'\"");
    PP("#define S(x) #x\nS(\"a\\nb\")", "\"\\\"a\\\\nb\\\"\"");
    pp_text(ctx, "#define S(x) #x\nS(a, b)", NULL); /* too many arguments */
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(cpp_macro, stringize_uses_unexpanded_argument)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define S(x) #x\n#define N 5\nS(N)", "\"N\"");
    PP("#define S(x) #x\n#define XS(x) S(x)\n#define N 5\nXS(N)", "\"5\"");
    ctx_destroy(ctx);
}

TEST(cpp_macro, paste)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define P(a,b) a##b\nP(x,y)", "xy");
    PP("#define P(a,b) a##b\nP(1,2)", "12");
    PP("#define P(a,b) a##b\nP(,x)", "x");
    PP("#define P(a,b) a##b\nP(x,)", "x");
    PP("#define P(a,b) a##b\nP(,)", "");
    PP("#define P(a,b) a##b\nP(+,+)", "++");
    PP("#define P(a,b) a##b\nP(<,<)", "<<");
    PP("#define P(a,b) a##b\nP(1,e+2)", "1e + 2");
    ctx_destroy(ctx);
}

TEST(cpp_macro, paste_result_is_rescanned)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define P(a,b) a##b\n#define xy 9\nP(x,y)", "9");
    PP("#define P(a) a##b\n#define ab 1\nP(a)", "1");
    ctx_destroy(ctx);
}

TEST(cpp_macro, paste_chain)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define t(x,y,z) x ## y ## z\nt(1,2,3)", "123");
    PP("#define t(x,y,z) x ## y ## z\nt(,4,5)", "45");
    PP("#define t(x,y,z) x ## y ## z\nt(6,,7)", "67");
    PP("#define t(x,y,z) x ## y ## z\nt(8,9,)", "89");
    PP("#define t(x,y,z) x ## y ## z\nt(10,,)", "10");
    PP("#define t(x,y,z) x ## y ## z\nt(,11,)", "11");
    PP("#define t(x,y,z) x ## y ## z\nt(,,12)", "12");
    PP("#define t(x,y,z) x ## y ## z\nt(,,)", "");
    ctx_destroy(ctx);
}

TEST(cpp_macro, paste_invalid)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#define P(a,b) a##b\nP(1,\"x\")", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(cpp_macro, hash_must_be_followed_by_a_parameter)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#define F(x) # y\nF(1)", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(cpp_macro, hashhash_at_the_ends)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#define F(x) ## x\nF(1)", NULL);
    pp_text(ctx, "#define G(x) x ##\nG(1)", NULL);
    CHECK_EQ(ctx->diag.n_errors, 2);
    ctx_destroy(ctx);
}

TEST(cpp_macro, variadic)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define V(...) f(__VA_ARGS__)\nV(1,2,3)", "f ( 1 , 2 , 3 )");
    PP("#define V(...) f(__VA_ARGS__)\nV()", "f ( )");
    PP("#define V(...) f(__VA_ARGS__)\nV(1)", "f ( 1 )");
    PP("#define V(a,...) f(a, __VA_ARGS__)\nV(1,2,3)", "f ( 1 , 2 , 3 )");
    PP("#define V(a,...) f(a, __VA_ARGS__)\nV(1)", "f ( 1 , )");
    PP("#define V(...) #__VA_ARGS__\nV(a, b)", "\"a, b\"");
    PP("#define V(...) #__VA_ARGS__\nV()", "\"\"");
    ctx_destroy(ctx);
}

TEST(cpp_macro, self_recursion)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define A A\nA", "A");
    PP("#define F(x) F(x)\nF(1)", "F ( 1 )");
    PP("#define F(x) G(x)\n#define G(x) F(x)\nF(1)", "F ( 1 )");
    ctx_destroy(ctx);
}

TEST(cpp_macro, mutual_recursion)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define A B\n#define B A\nA", "A");
    PP("#define A B\n#define B A\nA B", "A B");
    ctx_destroy(ctx);
}

TEST(cpp_macro, hide_set_argument_case)
{
    CompilerContext *ctx = ctx_create(NULL);
    /* f(f)(1): the argument f is not an invocation on its own, and the
       result must not be expanded again. */
    PP("#define f(x) x\nf(f)(1)", "f ( 1 )");
    PP("#define f(x) x\n#define g f\ng(g)(1)", "f ( 1 )");
    PP("#define f(x) x\n#define g f\n#define h g\nh(h)(1)", "f ( 1 )");
    ctx_destroy(ctx);
}

TEST(cpp_macro, hide_set_closing_paren)
{
    CompilerContext *ctx = ctx_create(NULL);
    /* The argument f is the name of the macro being replaced in the nested
       expansion, so it stays unexpanded even when (1) follows. */
    PP("#define f(x) x\n#define g(x) f(x)\ng(f)(1)", "f ( 1 )");
    ctx_destroy(ctx);
}

TEST(cpp_macro, standard_example_3)
{
    CompilerContext *ctx = ctx_create(NULL);
    const char *src =
        "#define x 3\n"
        "#define f(a) f(x * (a))\n"
        "#undef x\n"
        "#define x 2\n"
        "#define g f\n"
        "#define z z[0]\n"
        "#define h g(~\n"
        "#define m(a) a(w)\n"
        "#define w 0,1\n"
        "#define t(a) a\n"
        "f(y+1) + f(f(z)) % t(t(g)(0) + t)(1);\n"
        "g(x+(3,4)-w) | h 5) & m\n"
        "\t(f)^m(m);\n";
    PP(src,
       "f ( 2 * ( y + 1 ) ) + f ( 2 * ( f ( 2 * ( z [ 0 ] ) ) ) ) % f ( 2 * ( 0 ) ) + t ( 1 ) ; "
       "f ( 2 * ( 2 + ( 3 , 4 ) - 0 , 1 ) ) | f ( 2 * ( ~ 5 ) ) & f ( 2 * ( 0 , 1 ) ) ^ m ( 0 , 1 ) ;");
    ctx_destroy(ctx);
}

TEST(cpp_macro, standard_example_4)
{
    CompilerContext *ctx = ctx_create(NULL);
    const char *src =
        "#define str(s) # s\n"
        "#define xstr(s) str(s)\n"
        "#define debug(s, t) printf(\"x\" # s \"= %d, x\" # t \"= %s\", \\\n"
        "               x ## s, x ## t)\n"
        "#define INCFILE(n) vers ## n\n"
        "#define glue(a, b) a ## b\n"
        "#define xglue(a, b) glue(a, b)\n"
        "#define HIGHLOW \"hello\"\n"
        "#define LOW LOW \", world\"\n"
        "debug(1, 2);\n"
        "fputs(str(strncmp(\"abc\\0d\", \"abc\", '\\4') // this goes away\n"
        "\t== 0) str(: @\\n), s);\n"
        "glue(HIGH, LOW);\n"
        "xglue(HIGH, LOW)\n";
    PP(src,
       "printf ( \"x\" \"1\" \"= %d, x\" \"2\" \"= %s\" , x1 , x2 ) ; "
       "fputs ( \"strncmp(\\\"abc\\\\0d\\\", \\\"abc\\\", '\\\\4') == 0\" \": @\\n\" , s ) ; "
       "\"hello\" ; "
       "\"hello\" \", world\"");
    ctx_destroy(ctx);
}

TEST(cpp_macro, standard_example_5)
{
    CompilerContext *ctx = ctx_create(NULL);
    const char *src =
        "#define t(x,y,z) x ## y ## z\n"
        "int j[] = { t(1,2,3), t(,4,5), t(6,,7), t(8,9,),\n"
        "\tt(10,,), t(,11,), t(,,12), t(,,) };\n";
    PP(src, "int j [ ] = { 123 , 45 , 67 , 89 , 10 , 11 , 12 , } ;");
    ctx_destroy(ctx);
}

TEST(cpp_macro, standard_example_7)
{
    CompilerContext *ctx = ctx_create(NULL);
    const char *src =
        "#define debug(...) fprintf(stderr, __VA_ARGS__)\n"
        "#define showlist(...) puts(#__VA_ARGS__)\n"
        "#define report(test, ...) ((test)?puts(#test):\\\n"
        "\tprintf(__VA_ARGS__))\n"
        "debug(\"Flag\");\n"
        "debug(\"X = %d\\n\", x);\n"
        "showlist(The first, second, and third items.);\n"
        "report(x>y, \"x is %d but y is %d\", x, y);\n";
    PP(src,
       "fprintf ( stderr , \"Flag\" ) ; "
       "fprintf ( stderr , \"X = %d\\n\" , x ) ; "
       "puts ( \"The first, second, and third items.\" ) ; "
       "( ( x > y ) ? puts ( \"x>y\" ) : printf ( \"x is %d but y is %d\" , x , y ) ) ;");
    ctx_destroy(ctx);
}

TEST(cpp_macro, redefinition)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#define A 1\n#define A 1\nA", NULL);
    CHECK_EQ(ctx->diag.n_warnings, 0);
    pp_text(ctx, "#define A 1\n#define A 2\nA", NULL);
    CHECK_EQ(ctx->diag.n_warnings, 1);
    pp_text(ctx, "#define F(a) a\n#define F(a) a\nF(1)", NULL);
    CHECK_EQ(ctx->diag.n_warnings, 1);
    pp_text(ctx, "#define F(a) a\n#define F(b) b\nF(1)", NULL);
    CHECK_EQ(ctx->diag.n_warnings, 2);
    pp_text(ctx, "#define A 1\n#define A  1\nA", NULL);
    CHECK_EQ(ctx->diag.n_warnings, 2); /* extra spaces before the body do not count */
    ctx_destroy(ctx);
}

TEST(cpp_macro, undef)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define A 1\n#undef A\nA", "A");
    PP("#undef NEVER_DEFINED\nx", "x");
    PP("#define A 1\n#undef A\n#define A 2\nA", "2");
    ctx_destroy(ctx);
}

TEST(cpp_macro, argument_count_errors)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#define F(a,b) a b\nF(1)", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    pp_text(ctx, "#define F(a) a\nF(1,2)", NULL);
    CHECK_EQ(ctx->diag.n_errors, 2);
    pp_text(ctx, "#define F() 1\nF(2)", NULL);
    CHECK_EQ(ctx->diag.n_errors, 3);
    pp_text(ctx, "#define F(a) a\nF(1", NULL);
    CHECK_EQ(ctx->diag.n_errors, 4);
    ctx_destroy(ctx);
}

TEST(cpp_macro, invalid_definitions)
{
    CompilerContext *ctx = ctx_create(NULL);
    pp_text(ctx, "#define 1 2\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    pp_text(ctx, "#define F(1) 2\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 2);
    pp_text(ctx, "#define F(a,a) 2\n", NULL);
    CHECK_EQ(ctx->diag.n_errors, 3);
    ctx_destroy(ctx);
}

TEST(cpp_macro, hash_in_object_like_macro_is_a_token)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define H #\nH x", "# x");
    pp_text(ctx, "#define H2 ##\nH2 x", NULL);
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(cpp_macro, directive_in_expansion_is_not_a_directive)
{
    CompilerContext *ctx = ctx_create(NULL);
    PP("#define D #define\nD X 1", "# define X 1");
    ctx_destroy(ctx);
}

TEST(cpp_macro, expansion_budget)
{
    CompilerContext *ctx = ctx_create(NULL);
    uint32_t id = src_add_buffer(&ctx->src, "t.c",
                                 "#define A0 A1 A1\n#define A1 A2 A2\n#define A2 A3 A3\n"
                                 "#define A3 A4 A4\n#define A4 A5 A5\n#define A5 A6 A6\n"
                                 "#define A6 A7 A7\n#define A7 A8 A8\n#define A8 A9 A9\n"
                                 "#define A9 A10 A10\n#define A10 1 1\nA0\n",
                                 200);
    CppOptions co;
    memset(&co, 0, sizeof co);
    co.trigraphs = true;
    vec_init(&co.defines, ctx->arena, sizeof(const char *));
    vec_init(&co.undefs, ctx->arena, sizeof(const char *));
    vec_init(&co.pre_includes, ctx->arena, sizeof(const char *));
    vec_init(&co.include_dirs, ctx->arena, sizeof(IncludeDir));
    Cpp *cpp = cpp_create(ctx, &co);
    cpp_add_predefined(cpp);
    cpp_set_expand_budget(cpp, 100);
    size_t n = 0;
    cpp_run(cpp, id, &n);
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(cpp_macro, command_line_defines)
{
    CompilerContext *ctx = ctx_create(NULL);
    static const char *const defs[] = { "A=1", "F(x)=x+1", "G", NULL };
    CHECK_STR_EQ(pp_text(ctx, "A F(2) G", defs), "1 2 + 1 1");
    ctx_destroy(ctx);
}

void register_cpp_macro_tests(TestRegistry *r)
{
    TEST_ADD(r, cpp_macro, object_like);
    TEST_ADD(r, cpp_macro, object_like_is_rescanned);
    TEST_ADD(r, cpp_macro, function_like);
    TEST_ADD(r, cpp_macro, function_like_needs_a_paren);
    TEST_ADD(r, cpp_macro, invocation_may_span_lines);
    TEST_ADD(r, cpp_macro, nested_invocations);
    TEST_ADD(r, cpp_macro, arguments_are_fully_expanded);
    TEST_ADD(r, cpp_macro, stringize);
    TEST_ADD(r, cpp_macro, stringize_uses_unexpanded_argument);
    TEST_ADD(r, cpp_macro, paste);
    TEST_ADD(r, cpp_macro, paste_result_is_rescanned);
    TEST_ADD(r, cpp_macro, paste_chain);
    TEST_ADD(r, cpp_macro, paste_invalid);
    TEST_ADD(r, cpp_macro, hash_must_be_followed_by_a_parameter);
    TEST_ADD(r, cpp_macro, hashhash_at_the_ends);
    TEST_ADD(r, cpp_macro, variadic);
    TEST_ADD(r, cpp_macro, self_recursion);
    TEST_ADD(r, cpp_macro, mutual_recursion);
    TEST_ADD(r, cpp_macro, hide_set_argument_case);
    TEST_ADD(r, cpp_macro, hide_set_closing_paren);
    TEST_ADD(r, cpp_macro, standard_example_3);
    TEST_ADD(r, cpp_macro, standard_example_4);
    TEST_ADD(r, cpp_macro, standard_example_5);
    TEST_ADD(r, cpp_macro, standard_example_7);
    TEST_ADD(r, cpp_macro, redefinition);
    TEST_ADD(r, cpp_macro, undef);
    TEST_ADD(r, cpp_macro, argument_count_errors);
    TEST_ADD(r, cpp_macro, invalid_definitions);
    TEST_ADD(r, cpp_macro, hash_in_object_like_macro_is_a_token);
    TEST_ADD(r, cpp_macro, directive_in_expansion_is_not_a_directive);
    TEST_ADD(r, cpp_macro, expansion_budget);
    TEST_ADD(r, cpp_macro, command_line_defines);
}
