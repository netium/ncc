/* Translation phases 3, 5, 6 and 7: pp-token lexing and literal conversion. */
#ifndef NCC_LEX_LEXER_H
#define NCC_LEX_LEXER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "diag/diag.h"
#include "diag/source.h"
#include "lex/token.h"
#include "util/arena.h"
#include "util/intern.h"
#include "util/strbuf.h"

typedef struct Lexer {
    SrcFile     *file;
    Arena       *arena;
    InternTable *intern;
    Diag        *diag;
    size_t       pos; /* index into the cleaned text */
    bool         at_bol;
    bool         has_space;
    bool         emit_comments;
} Lexer;

void lex_init(Lexer *lx, SrcFile *file, Arena *arena, InternTable *intern,
              Diag *diag);

/* Produces the next pp-token. Returns false at end of file, having filled
   out with a TK_EOF token. */
bool lex_next(Lexer *lx, Token *out);

/* Lexes <...> or "..." for an #include operand. Returns false, consuming
   nothing, when no header name follows. */
bool lex_next_header_name(Lexer *lx, Token *out);

/* Value of a pp-number. For floats, bits holds the IEEE-754 pattern. */
bool lex_number_value(Diag *diag, const Token *pp, uint64_t *bits, LitKind *kind);

/* Value of a character constant. */
bool lex_char_value(Diag *diag, const Token *pp, int64_t *value, bool *wide);

/* Appends the bytes of a string literal, escapes resolved, to out. */
bool lex_string_value(Diag *diag, const Token *pp, StrBuf *out, bool *wide);

/* Phases 5-7: literals converted, adjacent strings joined, keywords
   recognised. Returns a new array of n_out tokens ending with TK_EOF. */
Token *lex_convert(Arena *arena, Diag *diag, Token *pp, size_t n, size_t *n_out);

/* Lexes a string that must contain exactly one pp-token. */
bool lex_one(Arena *arena, InternTable *intern, Diag *diag, const char *s,
             size_t len, Token *out);

#endif /* NCC_LEX_LEXER_H */
