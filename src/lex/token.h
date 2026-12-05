/* Preprocessing tokens and converted tokens. */
#ifndef NCC_LEX_TOKEN_H
#define NCC_LEX_TOKEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "diag/source.h"
#include "util/arena.h"

typedef enum {
    TK_EOF,
    TK_IDENT,
    TK_NUMBER,      /* pp-number */
    TK_CHAR,        /* character constant */
    TK_STRING,      /* string literal */
    TK_PUNCT,
    TK_HEADER_NAME, /* <...> or "..." inside #include */
    TK_OTHER,       /* a character that cannot form a token */
    TK_COMMENT,     /* only produced when comments are kept */
    TK_PLACEMARKER  /* internal to macro substitution */
} TokenKind;

enum {
    TF_BOL      = 1u << 0, /* first token of a logical line */
    TF_SPACE    = 1u << 1, /* preceded by whitespace or a comment */
    TF_MACRO    = 1u << 2, /* produced by macro expansion */
    TF_NOEXPAND = 1u << 3, /* never expand this identifier again */
    TF_PASTED   = 1u << 4, /* produced by the ## operator */
    TF_WIDE     = 1u << 5  /* L-prefixed character constant or string */
};

#define PUNCT_LIST(X) \
    X(P_LBRACKET, "[") X(P_RBRACKET, "]") X(P_LPAREN, "(") X(P_RPAREN, ")") \
    X(P_LBRACE, "{") X(P_RBRACE, "}") X(P_DOT, ".") X(P_ARROW, "->") \
    X(P_INC, "++") X(P_DEC, "--") X(P_AMP, "&") X(P_STAR, "*") \
    X(P_PLUS, "+") X(P_MINUS, "-") X(P_TILDE, "~") X(P_BANG, "!") \
    X(P_SLASH, "/") X(P_PERCENT, "%") X(P_SHL, "<<") X(P_SHR, ">>") \
    X(P_LT, "<") X(P_GT, ">") X(P_LE, "<=") X(P_GE, ">=") \
    X(P_EQEQ, "==") X(P_NE, "!=") X(P_CARET, "^") X(P_PIPE, "|") \
    X(P_ANDAND, "&&") X(P_OROR, "||") X(P_QUESTION, "?") X(P_COLON, ":") \
    X(P_SEMI, ";") X(P_ELLIPSIS, "...") X(P_ASSIGN, "=") \
    X(P_MUL_ASSIGN, "*=") X(P_DIV_ASSIGN, "/=") X(P_MOD_ASSIGN, "%=") \
    X(P_ADD_ASSIGN, "+=") X(P_SUB_ASSIGN, "-=") X(P_SHL_ASSIGN, "<<=") \
    X(P_SHR_ASSIGN, ">>=") X(P_AND_ASSIGN, "&=") X(P_XOR_ASSIGN, "^=") \
    X(P_OR_ASSIGN, "|=") X(P_COMMA, ",") X(P_HASH, "#") X(P_HASHHASH, "##")

typedef enum {
    P_NONE = 0,
#define X(id, s) id,
    PUNCT_LIST(X)
#undef X
    P_PUNCT_COUNT
} Punct;

/* Kept in strcmp order so that keyword_lookup can binary-search it. */
#define KEYWORD_LIST(X) \
    X(KW_BOOL, "_Bool") X(KW_COMPLEX, "_Complex") X(KW_IMAGINARY, "_Imaginary") \
    X(KW_AUTO, "auto") X(KW_BREAK, "break") X(KW_CASE, "case") X(KW_CHAR, "char") \
    X(KW_CONST, "const") X(KW_CONTINUE, "continue") X(KW_DEFAULT, "default") \
    X(KW_DO, "do") X(KW_DOUBLE, "double") X(KW_ELSE, "else") X(KW_ENUM, "enum") \
    X(KW_EXTERN, "extern") X(KW_FLOAT, "float") X(KW_FOR, "for") X(KW_GOTO, "goto") \
    X(KW_IF, "if") X(KW_INLINE, "inline") X(KW_INT, "int") X(KW_LONG, "long") \
    X(KW_REGISTER, "register") X(KW_RESTRICT, "restrict") X(KW_RETURN, "return") \
    X(KW_SHORT, "short") X(KW_SIGNED, "signed") X(KW_SIZEOF, "sizeof") \
    X(KW_STATIC, "static") X(KW_STRUCT, "struct") X(KW_SWITCH, "switch") \
    X(KW_TYPEDEF, "typedef") X(KW_UNION, "union") X(KW_UNSIGNED, "unsigned") \
    X(KW_VOID, "void") X(KW_VOLATILE, "volatile") X(KW_WHILE, "while")

typedef enum {
    KW_NONE = 0,
#define X(id, s) id,
    KEYWORD_LIST(X)
#undef X
    KW_KEYWORD_COUNT
} Keyword;

/* Type of a literal, decided when the pp-token is converted. */
typedef enum {
    LIT_NONE,
    LIT_INT,
    LIT_UINT,
    LIT_LONG,
    LIT_ULONG,
    LIT_LLONG,
    LIT_ULLONG,
    LIT_FLOAT,
    LIT_DOUBLE,
    LIT_LDOUBLE,
    LIT_CHAR,
    LIT_WCHAR
} LitKind;

/* Macro hide set: the names a token must not be expanded as again. */
typedef struct HideSet HideSet;
struct HideSet {
    const char *name; /* interned */
    HideSet   *next;
};

typedef struct Token {
    TokenKind   kind;
    uint16_t    id;      /* Keyword or Punct code, once known */
    uint16_t    flags;   /* TF_* */
    uint8_t     lit;     /* LitKind for converted literals */
    SrcLoc      loc;     /* where the text was written */
    SrcLoc      exp_loc; /* outermost macro invocation; equals loc otherwise */
    const char *text;    /* interned spelling */
    uint32_t    len;
    HideSet    *hs;
    union {
        uint64_t num; /* TK_NUMBER: integer value, or IEEE-754 bits for floats */
        int64_t  chr; /* TK_CHAR: value */
        struct {
            const char *data; /* bytes, terminator included */
            uint32_t    len;  /* number of bytes */
        } str; /* TK_STRING */
    } v;
} Token;

const char *punct_str(Punct p);
const char *keyword_str(Keyword k);
Keyword     keyword_lookup(const char *s, size_t len);
const char *token_kind_str(TokenKind k);

/* "';'", "identifier 'x'", "end of file", ... for diagnostics. */
const char *token_desc(const Token *t, Arena *arena);

static inline bool token_is(const Token *t, Punct p)
{
    return t->kind == TK_PUNCT && t->id == p;
}

static inline bool token_is_kw(const Token *t, Keyword k)
{
    return t->kind == TK_IDENT && t->id == k;
}

HideSet *hs_add(Arena *a, HideSet *hs, const char *name);
bool     hs_contains(const HideSet *hs, const char *name);
HideSet *hs_union(Arena *a, HideSet *x, HideSet *y);
HideSet *hs_intersect(Arena *a, HideSet *x, HideSet *y);

#endif /* NCC_LEX_TOKEN_H */
