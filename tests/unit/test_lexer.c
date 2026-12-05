#include "testlib/test.h"
#include "testlib/testutil.h"

#include "ctx.h"
#include "lex/lexer.h"

static bool is_punct(const Token *t, Punct p)
{
    return t->kind == TK_PUNCT && t->id == p;
}

TEST(lexer, simple_declaration)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "int x = 42;");
    REQUIRE(lx.n == 5);
    CHECK(lx.toks[0].kind == TK_IDENT);
    CHECK_STR_EQ(lx.toks[0].text, "int");
    CHECK(lx.toks[1].kind == TK_IDENT);
    CHECK_STR_EQ(lx.toks[1].text, "x");
    CHECK(is_punct(&lx.toks[2], P_ASSIGN));
    CHECK(lx.toks[3].kind == TK_NUMBER);
    CHECK_STR_EQ(lx.toks[3].text, "42");
    CHECK(is_punct(&lx.toks[4], P_SEMI));
    ctx_destroy(ctx);
}

TEST(lexer, flags_bol_and_space)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "a  b\nc\n  d");
    REQUIRE(lx.n == 4);
    CHECK(lx.toks[0].flags & TF_BOL);
    CHECK(!(lx.toks[0].flags & TF_SPACE));
    CHECK(!(lx.toks[1].flags & TF_BOL));
    CHECK(lx.toks[1].flags & TF_SPACE);
    CHECK(lx.toks[2].flags & TF_BOL);
    CHECK(!(lx.toks[2].flags & TF_SPACE));
    CHECK(lx.toks[3].flags & TF_BOL);
    CHECK(lx.toks[3].flags & TF_SPACE);
    ctx_destroy(ctx);
}

TEST(lexer, locations)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "int x;\n  y = 1;\n");
    const char *file;
    unsigned line, col;
    src_locate(&ctx->src, lx.toks[2].loc, &file, &line, &col); /* ';' on line 1 */
    CHECK_EQ(line, 1);
    CHECK_EQ(col, 6);
    src_locate(&ctx->src, lx.toks[3].loc, &file, &line, &col); /* 'y' on line 2 */
    CHECK_STR_EQ(file, "t.c");
    CHECK_EQ(line, 2);
    CHECK_EQ(col, 3);
    ctx_destroy(ctx);
}

TEST(lexer, identifiers)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "_a1 Z z9_ __");
    REQUIRE(lx.n == 4);
    for (size_t i = 0; i < lx.n; i++)
        CHECK(lx.toks[i].kind == TK_IDENT);
    CHECK_STR_EQ(lx.toks[0].text, "_a1");
    CHECK_STR_EQ(lx.toks[3].text, "__");
    ctx_destroy(ctx);
}

TEST(lexer, keywords_are_identifiers_until_converted)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed pp, conv;
    lex_text(ctx, &pp, "int while _Bool forx");
    CHECK(pp.toks[0].kind == TK_IDENT);
    CHECK_EQ(pp.toks[0].id, 0);
    lex_converted(ctx, &conv, "int while _Bool forx");
    CHECK_EQ(conv.toks[0].id, KW_INT);
    CHECK_EQ(conv.toks[1].id, KW_WHILE);
    CHECK_EQ(conv.toks[2].id, KW_BOOL);
    CHECK_EQ(conv.toks[3].id, 0);
    ctx_destroy(ctx);
}

TEST(lexer, keyword_table_is_complete)
{
    static const struct {
        const char *s;
        Keyword     k;
    } cases[] = {
        { "auto", KW_AUTO },       { "break", KW_BREAK },     { "case", KW_CASE },
        { "char", KW_CHAR },       { "const", KW_CONST },     { "continue", KW_CONTINUE },
        { "default", KW_DEFAULT }, { "do", KW_DO },           { "double", KW_DOUBLE },
        { "else", KW_ELSE },       { "enum", KW_ENUM },       { "extern", KW_EXTERN },
        { "float", KW_FLOAT },     { "for", KW_FOR },         { "goto", KW_GOTO },
        { "if", KW_IF },           { "inline", KW_INLINE },   { "int", KW_INT },
        { "long", KW_LONG },       { "register", KW_REGISTER }, { "restrict", KW_RESTRICT },
        { "return", KW_RETURN },   { "short", KW_SHORT },     { "signed", KW_SIGNED },
        { "sizeof", KW_SIZEOF },   { "static", KW_STATIC },   { "struct", KW_STRUCT },
        { "switch", KW_SWITCH },   { "typedef", KW_TYPEDEF }, { "union", KW_UNION },
        { "unsigned", KW_UNSIGNED }, { "void", KW_VOID },     { "volatile", KW_VOLATILE },
        { "while", KW_WHILE },     { "_Bool", KW_BOOL },     { "_Complex", KW_COMPLEX },
        { "_Imaginary", KW_IMAGINARY },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        CHECK_EQ(keyword_lookup(cases[i].s, strlen(cases[i].s)), cases[i].k);
        CHECK_STR_EQ(keyword_str(cases[i].k), cases[i].s);
    }
    CHECK_EQ(keyword_lookup("Int", 3), KW_NONE);
    CHECK_EQ(keyword_lookup("in", 2), KW_NONE);
    CHECK_EQ(keyword_lookup("integer", 7), KW_NONE);
    /* The table must stay sorted for the binary search. */
    for (int i = 2; i < KW_KEYWORD_COUNT; i++)
        CHECK(strcmp(keyword_str((Keyword)i - 1), keyword_str((Keyword)i)) < 0);
}

TEST(lexer, pp_numbers)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "1 0x1F 1.0e+5 0x1p-3 .5 1e 08 1u 1ULL 0b1 1..2 0x");
    REQUIRE(lx.n == 12);
    for (size_t i = 0; i < lx.n; i++)
        CHECK(lx.toks[i].kind == TK_NUMBER);
    CHECK_STR_EQ(lx.toks[2].text, "1.0e+5");
    CHECK_STR_EQ(lx.toks[3].text, "0x1p-3");
    CHECK_STR_EQ(lx.toks[4].text, ".5");
    CHECK_STR_EQ(lx.toks[5].text, "1e");
    CHECK_STR_EQ(lx.toks[10].text, "1..2");
    ctx_destroy(ctx);
}

TEST(lexer, pp_number_does_not_absorb_plus)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "x+1 a-2");
    REQUIRE(lx.n == 6);
    CHECK(lx.toks[0].kind == TK_IDENT);
    CHECK(is_punct(&lx.toks[1], P_PLUS));
    CHECK(lx.toks[2].kind == TK_NUMBER);
    CHECK_STR_EQ(lx.toks[2].text, "1");
    CHECK(is_punct(&lx.toks[4], P_MINUS));
    ctx_destroy(ctx);
}

TEST(lexer, punctuators_longest_match)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "-> ++ -- << >> <= >= == != && || ... <<= >>= *= /= %= += -= &= ^= |= ##");
    REQUIRE(lx.n == 23);
    CHECK(is_punct(&lx.toks[0], P_ARROW));
    CHECK(is_punct(&lx.toks[1], P_INC));
    CHECK(is_punct(&lx.toks[2], P_DEC));
    CHECK(is_punct(&lx.toks[3], P_SHL));
    CHECK(is_punct(&lx.toks[4], P_SHR));
    CHECK(is_punct(&lx.toks[5], P_LE));
    CHECK(is_punct(&lx.toks[6], P_GE));
    CHECK(is_punct(&lx.toks[7], P_EQEQ));
    CHECK(is_punct(&lx.toks[8], P_NE));
    CHECK(is_punct(&lx.toks[9], P_ANDAND));
    CHECK(is_punct(&lx.toks[10], P_OROR));
    CHECK(is_punct(&lx.toks[11], P_ELLIPSIS));
    CHECK(is_punct(&lx.toks[12], P_SHL_ASSIGN));
    CHECK(is_punct(&lx.toks[13], P_SHR_ASSIGN));
    CHECK(is_punct(&lx.toks[14], P_MUL_ASSIGN));
    CHECK(is_punct(&lx.toks[22], P_HASHHASH));
    ctx_destroy(ctx);
}

TEST(lexer, single_char_punctuators)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "[](){}.&*+-~!/%<>^|?:;=,#");
    REQUIRE(lx.n == 25);
    static const Punct expect[] = {
        P_LBRACKET, P_RBRACKET, P_LPAREN, P_RPAREN, P_LBRACE, P_RBRACE, P_DOT,
        P_AMP, P_STAR, P_PLUS, P_MINUS, P_TILDE, P_BANG, P_SLASH, P_PERCENT,
        P_LT, P_GT, P_CARET, P_PIPE, P_QUESTION, P_COLON, P_SEMI, P_ASSIGN,
        P_COMMA, P_HASH
    };
    for (size_t i = 0; i < 25; i++)
        CHECK(is_punct(&lx.toks[i], expect[i]));
    ctx_destroy(ctx);
}

TEST(lexer, digraphs)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "<: :> <% %> %: %:%:");
    REQUIRE(lx.n == 6);
    CHECK(is_punct(&lx.toks[0], P_LBRACKET));
    CHECK_STR_EQ(lx.toks[0].text, "<:");
    CHECK(is_punct(&lx.toks[1], P_RBRACKET));
    CHECK(is_punct(&lx.toks[2], P_LBRACE));
    CHECK(is_punct(&lx.toks[3], P_RBRACE));
    CHECK(is_punct(&lx.toks[4], P_HASH));
    CHECK(is_punct(&lx.toks[5], P_HASHHASH));
    ctx_destroy(ctx);
}

TEST(lexer, comments)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "a /* c1 */ b // c2\nc /* multi\nline */ d");
    REQUIRE(lx.n == 4);
    CHECK_STR_EQ(lx.toks[0].text, "a");
    CHECK(lx.toks[1].flags & TF_SPACE);
    CHECK_STR_EQ(lx.toks[1].text, "b");
    CHECK(lx.toks[2].flags & TF_BOL);
    CHECK_STR_EQ(lx.toks[2].text, "c");
    CHECK_STR_EQ(lx.toks[3].text, "d");
    ctx_destroy(ctx);
}

TEST(lexer, comment_tokens_when_kept)
{
    CompilerContext *ctx = ctx_create(NULL);
    uint32_t id = src_add_buffer(&ctx->src, "t.c", "a /* c */ b", 11);
    SrcFile *f = src_file(&ctx->src, id);
    src_prepare(f, ctx->arena, true);
    Lexer lx;
    lex_init(&lx, f, ctx->arena, &ctx->intern, &ctx->diag);
    lx.emit_comments = true;
    Vec v;
    vec_init(&v, ctx->arena, sizeof(Token));
    Token t;
    while (lex_next(&lx, &t))
        vec_push_val(&v, Token, t);
    REQUIRE(vec_len(&v) == 3);
    CHECK(vec_get(&v, Token, 1).kind == TK_COMMENT);
    CHECK_STR_EQ(vec_get(&v, Token, 1).text, "/* c */");
    ctx_destroy(ctx);
}

TEST(lexer, unterminated_comment)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "a /* never closed");
    CHECK_EQ(ctx->diag.n_errors, 1);
    CHECK_EQ(lx.n, 1);
    ctx_destroy(ctx);
}

TEST(lexer, line_splice_inside_tokens)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "in\\\nt x\\\n= 1;");
    REQUIRE(lx.n == 5);
    CHECK_STR_EQ(lx.toks[0].text, "int");
    CHECK_STR_EQ(lx.toks[1].text, "x");
    CHECK(is_punct(&lx.toks[2], P_ASSIGN));
    const char *file;
    unsigned line, col;
    src_locate(&ctx->src, lx.toks[1].loc, &file, &line, &col);
    CHECK_EQ(line, 2);
    ctx_destroy(ctx);
}

TEST(lexer, trigraphs_in_tokens)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "a ?\?= b");
    REQUIRE(lx.n == 3);
    CHECK(is_punct(&lx.toks[1], P_HASH));
    CHECK_STR_EQ(lx.toks[1].text, "#"); /* spelling after phase 1 */
    ctx_destroy(ctx);
}

TEST(lexer, string_literals)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "\"abc\" \"a\\\"b\" L\"wide\"");
    REQUIRE(lx.n == 3);
    CHECK(lx.toks[0].kind == TK_STRING);
    CHECK(!(lx.toks[0].flags & TF_WIDE));
    CHECK_STR_EQ(lx.toks[1].text, "\"a\\\"b\"");
    CHECK(lx.toks[2].flags & TF_WIDE);
    ctx_destroy(ctx);
}

TEST(lexer, unterminated_string)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "\"abc\nx");
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(lexer, char_constants)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "'a' '\\n' L'x' '\\''");
    REQUIRE(lx.n == 4);
    CHECK(lx.toks[0].kind == TK_CHAR);
    CHECK(!(lx.toks[0].flags & TF_WIDE));
    CHECK(lx.toks[2].flags & TF_WIDE);
    ctx_destroy(ctx);
}

TEST(lexer, header_names)
{
    CompilerContext *ctx = ctx_create(NULL);
    const char *text = "#include <stdio.h>\n#include \"a.h\"";
    uint32_t id = src_add_buffer(&ctx->src, "t.c", text, strlen(text));
    SrcFile *f = src_file(&ctx->src, id);
    src_prepare(f, ctx->arena, true);
    Lexer lx;
    lex_init(&lx, f, ctx->arena, &ctx->intern, &ctx->diag);
    Token t;
    lex_next(&lx, &t);
    CHECK(is_punct(&t, P_HASH));
    lex_next(&lx, &t);
    CHECK_STR_EQ(t.text, "include");
    REQUIRE(lex_next_header_name(&lx, &t));
    CHECK(t.kind == TK_HEADER_NAME);
    CHECK_STR_EQ(t.text, "<stdio.h>");
    lex_next(&lx, &t); /* newline, then # */
    lex_next(&lx, &t);
    REQUIRE(lex_next_header_name(&lx, &t));
    CHECK_STR_EQ(t.text, "\"a.h\"");
    ctx_destroy(ctx);
}

TEST(lexer, header_name_absent)
{
    CompilerContext *ctx = ctx_create(NULL);
    uint32_t id = src_add_buffer(&ctx->src, "t.c", "MACRO", 6);
    SrcFile *f = src_file(&ctx->src, id);
    src_prepare(f, ctx->arena, true);
    Lexer lx;
    lex_init(&lx, f, ctx->arena, &ctx->intern, &ctx->diag);
    Token t;
    CHECK(!lex_next_header_name(&lx, &t));
    CHECK(lex_next(&lx, &t));
    CHECK_STR_EQ(t.text, "MACRO");
    ctx_destroy(ctx);
}

TEST(lexer, stray_characters)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed pp, conv;
    lex_text(ctx, &pp, "a @ b $");
    CHECK(pp.toks[1].kind == TK_OTHER);
    CHECK(pp.toks[3].kind == TK_OTHER);
    lex_converted(ctx, &conv, "a @ b $");
    CHECK_EQ(ctx->diag.n_errors, 2);
    ctx_destroy(ctx);
}

TEST(lexer, eof_token)
{
    CompilerContext *ctx = ctx_create(NULL);
    uint32_t id = src_add_buffer(&ctx->src, "t.c", "x", 1);
    SrcFile *f = src_file(&ctx->src, id);
    src_prepare(f, ctx->arena, true);
    Lexer lx;
    lex_init(&lx, f, ctx->arena, &ctx->intern, &ctx->diag);
    Token t;
    CHECK(lex_next(&lx, &t));
    CHECK(!lex_next(&lx, &t));
    CHECK(t.kind == TK_EOF);
    ctx_destroy(ctx);
}

/* ---- literal conversion ---- */

static void check_int(CompilerContext *ctx, const char *text, uint64_t value, LitKind kind)
{
    Lexed lx;
    lex_converted(ctx, &lx, text);
    CHECK(lx.toks[0].kind == TK_NUMBER);
    CHECK_EQ(lx.toks[0].v.num, value);
    CHECK_EQ(lx.toks[0].lit, kind);
}

TEST(convert, integer_values_and_types)
{
    CompilerContext *ctx = ctx_create(NULL);
    check_int(ctx, "42", 42, LIT_INT);
    check_int(ctx, "0", 0, LIT_INT);
    check_int(ctx, "2147483647", 2147483647u, LIT_INT);
    check_int(ctx, "2147483648", 2147483648ull, LIT_LONG);
    check_int(ctx, "4294967295", 4294967295ull, LIT_LONG);
    check_int(ctx, "0xFFFFFFFF", 4294967295ull, LIT_UINT);
    check_int(ctx, "0x7FFFFFFF", 2147483647u, LIT_INT);
    check_int(ctx, "0777", 511, LIT_INT);
    check_int(ctx, "1u", 1, LIT_UINT);
    check_int(ctx, "1L", 1, LIT_LONG);
    check_int(ctx, "1UL", 1, LIT_ULONG);
    check_int(ctx, "1LL", 1, LIT_LLONG);
    check_int(ctx, "1ULL", 1, LIT_ULLONG);
    check_int(ctx, "1llu", 1, LIT_ULLONG);
    check_int(ctx, "9223372036854775807", 9223372036854775807ull, LIT_LONG);
    check_int(ctx, "18446744073709551615ULL", 18446744073709551615ull, LIT_ULLONG);
    check_int(ctx, "0xFFFFFFFFFFFFFFFF", 18446744073709551615ull, LIT_ULONG);
    ctx_destroy(ctx);
}

TEST(convert, invalid_integers)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "08 0x 1abc 0b1 18446744073709551616 1uu");
    CHECK_EQ(ctx->diag.n_errors, 6);
    /* A decimal constant that fits no type in its list has no type. */
    lex_converted(ctx, &lx, "18446744073709551615");
    CHECK_EQ(ctx->diag.n_errors, 7);
    ctx_destroy(ctx);
}

TEST(convert, floating_values)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "1.0 1e3 0x1p3 1.5f 2.5L .5");
    REQUIRE(lx.n >= 6);
    double d;
    memcpy(&d, &lx.toks[0].v.num, sizeof d);
    CHECK(d == 1.0);
    CHECK_EQ(lx.toks[0].lit, LIT_DOUBLE);
    memcpy(&d, &lx.toks[1].v.num, sizeof d);
    CHECK(d == 1000.0);
    memcpy(&d, &lx.toks[2].v.num, sizeof d);
    CHECK(d == 8.0);
    float f;
    memcpy(&f, &lx.toks[3].v.num, sizeof f);
    CHECK(f == 1.5f);
    CHECK_EQ(lx.toks[3].lit, LIT_FLOAT);
    CHECK_EQ(lx.toks[4].lit, LIT_LDOUBLE);
    memcpy(&d, &lx.toks[5].v.num, sizeof d);
    CHECK(d == 0.5);
    ctx_destroy(ctx);
}

TEST(convert, character_values)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "'a' '\\n' '\\0' '\\x41' '\\101' '\\xff' L'x'");
    CHECK_EQ(lx.toks[0].v.chr, 'a');
    CHECK_EQ(lx.toks[0].lit, LIT_CHAR);
    CHECK_EQ(lx.toks[1].v.chr, '\n');
    CHECK_EQ(lx.toks[2].v.chr, 0);
    CHECK_EQ(lx.toks[3].v.chr, 'A');
    CHECK_EQ(lx.toks[4].v.chr, 'A');
    CHECK_EQ(lx.toks[5].v.chr, -1);
    CHECK_EQ(lx.toks[6].v.chr, 'x');
    CHECK_EQ(lx.toks[6].lit, LIT_WCHAR);
    ctx_destroy(ctx);
}

TEST(convert, multichar_constant)
{
    CompilerContext *ctx = ctx_create(NULL);
    ctx->diag.wall = true;
    Lexed lx;
    lex_converted(ctx, &lx, "'ab'");
    CHECK_EQ(lx.toks[0].v.chr, ('a' << 8) | 'b');
    CHECK_EQ(ctx->diag.n_warnings, 1);
    ctx_destroy(ctx);
}

TEST(convert, empty_and_invalid_char)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "'' '\\q' '\\x'");
    CHECK_EQ(ctx->diag.n_errors, 3);
    ctx_destroy(ctx);
}

TEST(convert, string_values)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "\"abc\"");
    CHECK_EQ(lx.toks[0].v.str.len, 4);
    CHECK(memcmp(lx.toks[0].v.str.data, "abc", 4) == 0);

    lex_converted(ctx, &lx, "\"a\\n\\t\\\\\\\"\\x41\\101\"");
    CHECK_EQ(lx.toks[0].v.str.len, 8);
    CHECK(memcmp(lx.toks[0].v.str.data, "a\n\t\\\"AA", 8) == 0);

    lex_converted(ctx, &lx, "L\"ab\"");
    CHECK(lx.toks[0].flags & TF_WIDE);
    CHECK_EQ(lx.toks[0].v.str.len, 12);
    const unsigned char *w = (const unsigned char *)lx.toks[0].v.str.data;
    CHECK_EQ(w[0], 'a');
    CHECK_EQ(w[4], 'b');
    CHECK_EQ(w[8], 0);
    ctx_destroy(ctx);
}

TEST(convert, string_concatenation)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "\"ab\" \"cd\" \"e\"");
    CHECK_EQ(lx.toks[0].v.str.len, 6);
    CHECK(memcmp(lx.toks[0].v.str.data, "abcde", 6) == 0);
    CHECK_STR_EQ(lx.toks[0].text, "\"ab\"");
    ctx_destroy(ctx);
}

TEST(convert, mixed_string_prefixes)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "\"a\" L\"b\"");
    CHECK_EQ(ctx->diag.n_errors, 1);
    ctx_destroy(ctx);
}

TEST(convert, universal_character_names)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "\"\\u00e9\"");
    CHECK_EQ(lx.toks[0].v.str.len, 3);
    CHECK(memcmp(lx.toks[0].v.str.data, "\xc3\xa9", 3) == 0);

    lex_converted(ctx, &lx, "L\"\\u00e9\"");
    CHECK_EQ(lx.toks[0].v.str.len, 8);
    const unsigned char *w = (const unsigned char *)lx.toks[0].v.str.data;
    CHECK_EQ(w[0], 0xe9);
    CHECK_EQ(w[1], 0);
    ctx_destroy(ctx);
}

TEST(convert, escape_out_of_range)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "\"\\x1ff\" \"\\uD800\"");
    CHECK_EQ(ctx->diag.n_errors, 2);
    ctx_destroy(ctx);
}

TEST(convert, identifiers_with_ucn)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_converted(ctx, &lx, "a\\u00e9b");
    CHECK(lx.toks[0].kind == TK_IDENT);
    CHECK_STR_EQ(lx.toks[0].text, "a\\u00e9b");
    ctx_destroy(ctx);
}

TEST(lexer, lex_one)
{
    CompilerContext *ctx = ctx_create(NULL);
    Token t;
    CHECK(lex_one(ctx->arena, &ctx->intern, &ctx->diag, "abc", 3, &t));
    CHECK(t.kind == TK_IDENT);
    CHECK_STR_EQ(t.text, "abc");
    CHECK(!lex_one(ctx->arena, &ctx->intern, &ctx->diag, "a b", 3, &t));
    CHECK(!lex_one(ctx->arena, &ctx->intern, &ctx->diag, "", 0, &t));
    CHECK(!lex_one(ctx->arena, &ctx->intern, &ctx->diag, "1 2", 3, &t));
    ctx_destroy(ctx);
}

TEST(token, descriptions)
{
    CompilerContext *ctx = ctx_create(NULL);
    Lexed lx;
    lex_text(ctx, &lx, "x 1 \"s\" +");
    CHECK_STR_EQ(token_desc(&lx.toks[0], ctx->arena), "identifier 'x'");
    CHECK_STR_EQ(token_desc(&lx.toks[1], ctx->arena), "number '1'");
    CHECK_STR_EQ(token_desc(&lx.toks[2], ctx->arena), "string literal \"s\"");
    CHECK_STR_EQ(token_desc(&lx.toks[3], ctx->arena), "'+'");
    Token eof;
    memset(&eof, 0, sizeof eof);
    eof.kind = TK_EOF;
    CHECK_STR_EQ(token_desc(&eof, ctx->arena), "end of file");
    ctx_destroy(ctx);
}

TEST(token, hide_sets)
{
    CompilerContext *ctx = ctx_create(NULL);
    Arena *a = ctx->arena;
    const char *x = intern_cstr(&ctx->intern, "x");
    const char *y = intern_cstr(&ctx->intern, "y");
    const char *z = intern_cstr(&ctx->intern, "z");
    HideSet *hs = NULL;
    CHECK(!hs_contains(hs, x));
    hs = hs_add(a, hs, x);
    hs = hs_add(a, hs, y);
    hs = hs_add(a, hs, x); /* duplicate is a no-op */
    CHECK(hs_contains(hs, x));
    CHECK(hs_contains(hs, y));
    CHECK(!hs_contains(hs, z));
    HideSet *other = hs_add(a, NULL, y);
    other = hs_add(a, other, z);
    HideSet *u = hs_union(a, hs, other);
    CHECK(hs_contains(u, x) && hs_contains(u, y) && hs_contains(u, z));
    HideSet *inter = hs_intersect(a, hs, other);
    CHECK(hs_contains(inter, y));
    CHECK(!hs_contains(inter, x));
    CHECK(!hs_contains(inter, z));
    ctx_destroy(ctx);
}

void register_lexer_tests(TestRegistry *r)
{
    TEST_ADD(r, lexer, simple_declaration);
    TEST_ADD(r, lexer, flags_bol_and_space);
    TEST_ADD(r, lexer, locations);
    TEST_ADD(r, lexer, identifiers);
    TEST_ADD(r, lexer, keywords_are_identifiers_until_converted);
    TEST_ADD(r, lexer, keyword_table_is_complete);
    TEST_ADD(r, lexer, pp_numbers);
    TEST_ADD(r, lexer, pp_number_does_not_absorb_plus);
    TEST_ADD(r, lexer, punctuators_longest_match);
    TEST_ADD(r, lexer, single_char_punctuators);
    TEST_ADD(r, lexer, digraphs);
    TEST_ADD(r, lexer, comments);
    TEST_ADD(r, lexer, comment_tokens_when_kept);
    TEST_ADD(r, lexer, unterminated_comment);
    TEST_ADD(r, lexer, line_splice_inside_tokens);
    TEST_ADD(r, lexer, trigraphs_in_tokens);
    TEST_ADD(r, lexer, string_literals);
    TEST_ADD(r, lexer, unterminated_string);
    TEST_ADD(r, lexer, char_constants);
    TEST_ADD(r, lexer, header_names);
    TEST_ADD(r, lexer, header_name_absent);
    TEST_ADD(r, lexer, stray_characters);
    TEST_ADD(r, lexer, eof_token);
    TEST_ADD(r, convert, integer_values_and_types);
    TEST_ADD(r, convert, invalid_integers);
    TEST_ADD(r, convert, floating_values);
    TEST_ADD(r, convert, character_values);
    TEST_ADD(r, convert, multichar_constant);
    TEST_ADD(r, convert, empty_and_invalid_char);
    TEST_ADD(r, convert, string_values);
    TEST_ADD(r, convert, string_concatenation);
    TEST_ADD(r, convert, mixed_string_prefixes);
    TEST_ADD(r, convert, universal_character_names);
    TEST_ADD(r, convert, escape_out_of_range);
    TEST_ADD(r, convert, identifiers_with_ucn);
    TEST_ADD(r, lexer, lex_one);
    TEST_ADD(r, token, descriptions);
    TEST_ADD(r, token, hide_sets);
}
