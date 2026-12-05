#include "testlib/test.h"
#include "testlib/testutil.h"

#include "ctx.h"

/* Preprocesses "#if <cond>\nT\n#else\nF\n#endif" and checks the branch. */
static void check_if(CompilerContext *ctx, const char *cond, bool expected)
{
    char *src = arena_printf(ctx->arena, "#if %s\nT\n#else\nF\n#endif\n", cond);
    char *got = pp_text(ctx, src, NULL);
    if (strcmp(got, expected ? "T" : "F") != 0)
        test_fail(__FILE__, __LINE__, "#if %s: got '%s', expected '%s'", cond, got,
                  expected ? "T" : "F");
}

static void check_if_defs(CompilerContext *ctx, const char *cond, bool expected,
                          const char *const *defs)
{
    char *src = arena_printf(ctx->arena, "#if %s\nT\n#else\nF\n#endif\n", cond);
    char *got = pp_text(ctx, src, defs);
    if (strcmp(got, expected ? "T" : "F") != 0)
        test_fail(__FILE__, __LINE__, "#if %s: got '%s', expected '%s'", cond, got,
                  expected ? "T" : "F");
}

static void check_if_error(CompilerContext *ctx, const char *cond)
{
    unsigned before = ctx->diag.n_errors;
    char *src = arena_printf(ctx->arena, "#if %s\nT\n#endif\n", cond);
    pp_text(ctx, src, NULL);
    if (ctx->diag.n_errors == before)
        test_fail(__FILE__, __LINE__, "#if %s: expected a diagnostic", cond);
}

TEST(cpp_expr, arithmetic)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "1", true);
    check_if(ctx, "0", false);
    check_if(ctx, "1 + 2 == 3", true);
    check_if(ctx, "1 + 2 * 3 == 7", true);
    check_if(ctx, "(1 + 2) * 3 == 9", true);
    check_if(ctx, "10 / 3 == 3", true);
    check_if(ctx, "10 % 3 == 1", true);
    check_if(ctx, "-5 + 5 == 0", true);
    check_if(ctx, "1 - 2 == -1", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, precedence)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "2 + 3 * 4 == 14", true);
    check_if(ctx, "1 << 2 + 1 == 8", true);
    check_if(ctx, "1 | 2 & 3 == 3", true);
    check_if(ctx, "1 ^ 2 | 4 == 7", true);
    check_if(ctx, "1 + 2 == 3 && 4 - 1 == 3", true);
    check_if(ctx, "0 || 1 && 0", false);
    check_if(ctx, "(1 ? 2 : 3) == 2", true);
    check_if(ctx, "(0 ? 2 : 3) == 3", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, comparisons)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "1 < 2", true);
    check_if(ctx, "2 < 1", false);
    check_if(ctx, "2 <= 2", true);
    check_if(ctx, "3 > 2", true);
    check_if(ctx, "3 >= 4", false);
    check_if(ctx, "1 == 1", true);
    check_if(ctx, "1 != 1", false);
    ctx_destroy(ctx);
}

TEST(cpp_expr, signedness)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "-1 < 0", true);
    check_if(ctx, "-1 < 0u", false);
    check_if(ctx, "-1 > 0u", true);
    check_if(ctx, "0u - 1 > 0", true);
    check_if(ctx, "1u - 2u < 0", false);
    check_if(ctx, "18446744073709551615 > 0", true);
    check_if(ctx, "9223372036854775807 + 0 > 0", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, bitwise_and_shifts)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "(6 & 3) == 2", true);
    check_if(ctx, "(6 | 3) == 7", true);
    check_if(ctx, "(6 ^ 3) == 5", true);
    check_if(ctx, "~0 == -1", true);
    check_if(ctx, "(1 << 4) == 16", true);
    check_if(ctx, "(256 >> 4) == 16", true);
    check_if(ctx, "(-16 >> 2) == -4", true);
    check_if(ctx, "(1 << 62) > 0", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, logical_and_unary)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "1 && 1", true);
    check_if(ctx, "1 && 0", false);
    check_if(ctx, "0 || 1", true);
    check_if(ctx, "0 || 0", false);
    check_if(ctx, "!0", true);
    check_if(ctx, "!1", false);
    check_if(ctx, "!!5", true);
    check_if(ctx, "+1 == 1", true);
    check_if(ctx, "-(-1) == 1", true);
    check_if(ctx, "~~7 == 7", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, ternary)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "(1 ? 2 : 3) == 2", true);
    check_if(ctx, "(0 ? 2 : 3) == 3", true);
    check_if(ctx, "(1 ? 1 : 1 / 0) == 1", true);   /* unevaluated branch */
    check_if(ctx, "(0 ? 1 / 0 : 1) == 1", true);
    check_if(ctx, "1 ? 0 : 1", false);
    ctx_destroy(ctx);
}

TEST(cpp_expr, short_circuit)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "0 && 1 / 0", false);
    check_if(ctx, "1 || 1 / 0", true);
    check_if(ctx, "1 && 0 || 1", true);
    check_if(ctx, "0 && (1/0) && 1", false);
    ctx_destroy(ctx);
}

TEST(cpp_expr, defined_operator)
{
    CompilerContext *ctx = ctx_create(NULL);
    static const char *const defs[] = { "A", NULL };
    char *src = "#if defined A && defined(A) && !defined B\nT\n#else\nF\n#endif\n";
    CHECK_STR_EQ(pp_text(ctx, src, defs), "T");
    src = "#ifdef A\nT\n#endif\n";
    CHECK_STR_EQ(pp_text(ctx, src, defs), "T");
    src = "#ifndef B\nT\n#endif\n";
    CHECK_STR_EQ(pp_text(ctx, src, defs), "T");
    src = "#ifdef B\nT\n#else\nF\n#endif\n";
    CHECK_STR_EQ(pp_text(ctx, src, defs), "F");
    ctx_destroy(ctx);
}

TEST(cpp_expr, undefined_identifiers_are_zero)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "UNDEFINED == 0", true);
    check_if(ctx, "UNDEFINED", false);
    check_if(ctx, "sizeof == 0", true); /* keywords are ordinary identifiers */
    check_if(ctx, "int == 0", true);
    check_if(ctx, "defined UNDEFINED == 0", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, macros_are_expanded_first)
{
    CompilerContext *ctx = ctx_create(NULL);
    static const char *const defs[] = { "N=5", "M(x)=((x)+1)", NULL };
    check_if_defs(ctx, "N == 5", true, defs);
    check_if_defs(ctx, "M(N) == 6", true, defs);
    check_if_defs(ctx, "M(1) * 2 == 4", true, defs);
    ctx_destroy(ctx);
}

TEST(cpp_expr, character_constants)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if(ctx, "'a' == 97", true);
    check_if(ctx, "'\\n' == 10", true);
    check_if(ctx, "'\\0' == 0", true);
    check_if(ctx, "'A' < 'B'", true);
    ctx_destroy(ctx);
}

TEST(cpp_expr, division_by_zero)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if_error(ctx, "1 / 0");
    check_if_error(ctx, "1 % 0");
    check_if_error(ctx, "0 ? 1 : 1 / 0");
    ctx_destroy(ctx);
}

TEST(cpp_expr, invalid_expressions)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_if_error(ctx, "1.5");
    check_if_error(ctx, "(1 + 2");
    check_if_error(ctx, "1 +");
    check_if_error(ctx, "\"str\"");
    check_if_error(ctx, "1 2");
    ctx_destroy(ctx);
}

TEST(cpp_expr, empty_condition)
{
    CompilerContext *ctx = ctx_create(NULL);
    unsigned before = ctx->diag.n_errors;
    pp_text(ctx, "#if\nT\n#endif\n", NULL);
    CHECK(ctx->diag.n_errors > before);
    ctx_destroy(ctx);
}

TEST(cpp_expr, elif_uses_the_same_evaluator)
{
    CompilerContext *ctx = ctx_create(NULL);
    CHECK_STR_EQ(pp_text(ctx, "#if 0\nA\n#elif 1\nB\n#elif 1\nC\n#else\nD\n#endif\n", NULL),
                 "B");
    CHECK_STR_EQ(pp_text(ctx, "#if 0\nA\n#elif 0\nB\n#else\nC\n#endif\n", NULL), "C");
    ctx_destroy(ctx);
}

void register_cpp_expr_tests(TestRegistry *r)
{
    TEST_ADD(r, cpp_expr, arithmetic);
    TEST_ADD(r, cpp_expr, precedence);
    TEST_ADD(r, cpp_expr, comparisons);
    TEST_ADD(r, cpp_expr, signedness);
    TEST_ADD(r, cpp_expr, bitwise_and_shifts);
    TEST_ADD(r, cpp_expr, logical_and_unary);
    TEST_ADD(r, cpp_expr, ternary);
    TEST_ADD(r, cpp_expr, short_circuit);
    TEST_ADD(r, cpp_expr, defined_operator);
    TEST_ADD(r, cpp_expr, undefined_identifiers_are_zero);
    TEST_ADD(r, cpp_expr, macros_are_expanded_first);
    TEST_ADD(r, cpp_expr, character_constants);
    TEST_ADD(r, cpp_expr, division_by_zero);
    TEST_ADD(r, cpp_expr, invalid_expressions);
    TEST_ADD(r, cpp_expr, empty_condition);
    TEST_ADD(r, cpp_expr, elif_uses_the_same_evaluator);
}
