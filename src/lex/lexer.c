#include "lex/lexer.h"

#include <stdlib.h>
#include <string.h>

/* ---- character helpers ---- */

static int hexval(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static bool is_ident_start(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_ident_cont(int c)
{
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

static bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

/* Recognises \uXXXX and \UXXXXXXXX at s[i]. */
static bool ucn_at(const char *s, size_t n, size_t i, size_t *adv)
{
    if (i + 1 >= n || s[i] != '\\')
        return false;
    int want = s[i + 1] == 'u' ? 4 : (s[i + 1] == 'U' ? 8 : 0);
    if (want == 0)
        return false;
    if (i + 2 + (size_t)want > n)
        return false;
    for (int k = 0; k < want; k++)
        if (hexval((unsigned char)s[i + 2 + (size_t)k]) < 0)
            return false;
    *adv = 2 + (size_t)want;
    return true;
}

static bool ucn_start(const char *s, size_t n, size_t i)
{
    return i + 1 < n && s[i] == '\\' && (s[i + 1] == 'u' || s[i + 1] == 'U');
}

/* ---- lexer ---- */

typedef struct PunctEntry {
    const char *s;
    uint8_t     len;
    Punct       id;
} PunctEntry;

/* Longest first, so the first match is the longest match. */
static const PunctEntry punct_table[] = {
    { "%:%:", 4, P_HASHHASH },
    { "...", 3, P_ELLIPSIS },
    { "<<=", 3, P_SHL_ASSIGN },
    { ">>=", 3, P_SHR_ASSIGN },
    { "->", 2, P_ARROW },
    { "++", 2, P_INC },
    { "--", 2, P_DEC },
    { "<<", 2, P_SHL },
    { ">>", 2, P_SHR },
    { "<=", 2, P_LE },
    { ">=", 2, P_GE },
    { "==", 2, P_EQEQ },
    { "!=", 2, P_NE },
    { "&&", 2, P_ANDAND },
    { "||", 2, P_OROR },
    { "*=", 2, P_MUL_ASSIGN },
    { "/=", 2, P_DIV_ASSIGN },
    { "%=", 2, P_MOD_ASSIGN },
    { "+=", 2, P_ADD_ASSIGN },
    { "-=", 2, P_SUB_ASSIGN },
    { "&=", 2, P_AND_ASSIGN },
    { "^=", 2, P_XOR_ASSIGN },
    { "|=", 2, P_OR_ASSIGN },
    { "##", 2, P_HASHHASH },
    { "<:", 2, P_LBRACKET },
    { ":>", 2, P_RBRACKET },
    { "<%", 2, P_LBRACE },
    { "%>", 2, P_RBRACE },
    { "%:", 2, P_HASH },
    { "[", 1, P_LBRACKET },
    { "]", 1, P_RBRACKET },
    { "(", 1, P_LPAREN },
    { ")", 1, P_RPAREN },
    { "{", 1, P_LBRACE },
    { "}", 1, P_RBRACE },
    { ".", 1, P_DOT },
    { "&", 1, P_AMP },
    { "*", 1, P_STAR },
    { "+", 1, P_PLUS },
    { "-", 1, P_MINUS },
    { "~", 1, P_TILDE },
    { "!", 1, P_BANG },
    { "/", 1, P_SLASH },
    { "%", 1, P_PERCENT },
    { "<", 1, P_LT },
    { ">", 1, P_GT },
    { "^", 1, P_CARET },
    { "|", 1, P_PIPE },
    { "?", 1, P_QUESTION },
    { ":", 1, P_COLON },
    { ";", 1, P_SEMI },
    { "=", 1, P_ASSIGN },
    { ",", 1, P_COMMA },
    { "#", 1, P_HASH },
};

static const char *lex_buf(const Lexer *lx, size_t *len)
{
    if (lx->file->prepared) {
        *len = lx->file->clean_len;
        return lx->file->clean;
    }
    *len = lx->file->size;
    return lx->file->data;
}

void lex_init(Lexer *lx, SrcFile *file, Arena *arena, InternTable *intern,
              Diag *diag)
{
    lx->file = file;
    lx->arena = arena;
    lx->intern = intern;
    lx->diag = diag;
    lx->pos = 0;
    lx->at_bol = true;
    lx->has_space = false;
    lx->emit_comments = false;
}

static void tok_start(Lexer *lx, Token *t, TokenKind kind, size_t start)
{
    memset(t, 0, sizeof *t);
    t->kind = kind;
    t->loc.file = lx->file->id;
    t->loc.off = (uint32_t)start;
    t->exp_loc = t->loc;
    t->flags = (uint16_t)((lx->at_bol ? TF_BOL : 0) | (lx->has_space ? TF_SPACE : 0));
    lx->at_bol = false;
    lx->has_space = false;
}

static void tok_finish(Lexer *lx, Token *t, const char *s, size_t start, size_t end)
{
    t->text = intern(lx->intern, s + start, end - start);
    t->len = (uint32_t)(end - start);
    lx->pos = end;
}

static SrcLoc loc_at(const Lexer *lx, size_t off)
{
    SrcLoc l;
    l.file = lx->file->id;
    l.off = (uint32_t)off;
    return l;
}

/* Scans a quoted literal body starting at `i` (just after the opening quote).
   Returns the index of the closing quote, or n when unterminated. */
/* Scans a quoted literal body starting at `i` (just after the opening quote).
   Returns the index just past the closing quote. For an unterminated literal
   it reports the error and returns the position of the newline, or n at the
   end of the file, so that the rest of the input is still tokenised. */
static size_t lex_quoted(Lexer *lx, const char *s, size_t n, size_t i, char quote,
                         size_t start)
{
    DiagId id = quote == '"' ? ERR_UNTERMINATED_STRING : ERR_UNTERMINATED_CHAR;
    while (i < n) {
        char c = s[i];
        if (c == quote)
            return i + 1;
        if (c == '\n') {
            if (lx->diag)
                diag_report(lx->diag, id, loc_at(lx, start));
            return i;
        }
        if (c == '\\' && i + 1 < n) {
            i += 2;
            continue;
        }
        i++;
    }
    if (lx->diag)
        diag_report(lx->diag, id, loc_at(lx, start));
    return n;
}

bool lex_next(Lexer *lx, Token *out)
{
    size_t n;
    const char *s = lex_buf(lx, &n);

    for (;;) {
        if (lx->pos >= n) {
            tok_start(lx, out, TK_EOF, lx->pos);
            out->text = "";
            out->len = 0;
            return false;
        }
        char c = s[lx->pos];
        if (c == '\n') {
            lx->pos++;
            lx->at_bol = true;
            lx->has_space = false;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r') {
            lx->pos++;
            lx->has_space = true;
            continue;
        }
        if (c == '/' && lx->pos + 1 < n && s[lx->pos + 1] == '*') {
            size_t start = lx->pos;
            size_t i = lx->pos + 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/'))
                i++;
            if (i + 1 >= n) {
                if (lx->diag)
                    diag_report(lx->diag, ERR_UNTERMINATED_COMMENT, loc_at(lx, start));
                lx->pos = n;
            } else {
                lx->pos = i + 2;
            }
            if (lx->emit_comments) {
                tok_start(lx, out, TK_COMMENT, start);
                tok_finish(lx, out, s, start, lx->pos);
                return true;
            }
            lx->has_space = true;
            continue;
        }
        if (c == '/' && lx->pos + 1 < n && s[lx->pos + 1] == '/') {
            size_t start = lx->pos;
            size_t i = lx->pos + 2;
            while (i < n && s[i] != '\n')
                i++;
            lx->pos = i;
            if (lx->emit_comments) {
                tok_start(lx, out, TK_COMMENT, start);
                tok_finish(lx, out, s, start, lx->pos);
                return true;
            }
            lx->has_space = true;
            continue;
        }
        break;
    }

    size_t start = lx->pos;
    char c = s[start];

    /* string literal */
    if (c == '"' || (c == 'L' && start + 1 < n && s[start + 1] == '"')) {
        size_t body = start + (c == 'L' ? 2 : 1);
        size_t end = lex_quoted(lx, s, n, body, '"', start);
        tok_start(lx, out, TK_STRING, start);
        if (c == 'L')
            out->flags |= TF_WIDE;
        tok_finish(lx, out, s, start, end);
        return true;
    }

    /* character constant */
    if (c == '\'' || (c == 'L' && start + 1 < n && s[start + 1] == '\'')) {
        size_t body = start + (c == 'L' ? 2 : 1);
        size_t end = lex_quoted(lx, s, n, body, '\'', start);
        tok_start(lx, out, TK_CHAR, start);
        if (c == 'L')
            out->flags |= TF_WIDE;
        tok_finish(lx, out, s, start, end);
        return true;
    }

    /* identifier */
    if (is_ident_start((unsigned char)c) || ucn_start(s, n, start)) {
        size_t i = start;
        for (;;) {
            if (i < n && is_ident_cont((unsigned char)s[i])) {
                i++;
                continue;
            }
            if (ucn_start(s, n, i)) {
                size_t k;
                if (ucn_at(s, n, i, &k)) {
                    i += k;
                    continue;
                }
                if (lx->diag)
                    diag_report(lx->diag, ERR_BAD_UCN, loc_at(lx, i));
                break;
            }
            break;
        }
        if (i > start) {
            tok_start(lx, out, TK_IDENT, start);
            tok_finish(lx, out, s, start, i);
            return true;
        }
        /* malformed UCN: fall through and lex the backslash alone */
    }

    /* pp-number */
    if (is_digit((unsigned char)c) ||
        (c == '.' && start + 1 < n && is_digit((unsigned char)s[start + 1]))) {
        size_t i = start + 1;
        while (i < n) {
            char d = s[i];
            /* The exponent sign must be tested before the identifier
               characters, because e, E, p and P are identifier characters. */
            if ((d == 'e' || d == 'E' || d == 'p' || d == 'P') && i + 1 < n &&
                (s[i + 1] == '+' || s[i + 1] == '-')) {
                i += 2;
                continue;
            }
            if (is_ident_cont((unsigned char)d) || d == '.') {
                i++;
                continue;
            }
            break;
        }
        tok_start(lx, out, TK_NUMBER, start);
        tok_finish(lx, out, s, start, i);
        return true;
    }

    /* punctuator */
    for (size_t k = 0; k < sizeof punct_table / sizeof punct_table[0]; k++) {
        const PunctEntry *pe = &punct_table[k];
        if (start + pe->len <= n && memcmp(s + start, pe->s, pe->len) == 0) {
            tok_start(lx, out, TK_PUNCT, start);
            out->id = (uint16_t)pe->id;
            tok_finish(lx, out, s, start, start + pe->len);
            return true;
        }
    }

    /* anything else is a single-character pp-token */
    tok_start(lx, out, TK_OTHER, start);
    tok_finish(lx, out, s, start, start + 1);
    return true;
}

bool lex_next_header_name(Lexer *lx, Token *out)
{
    size_t n;
    const char *s = lex_buf(lx, &n);
    bool save_bol = lx->at_bol, save_space = lx->has_space;

    size_t i = lx->pos;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\v' || s[i] == '\f' ||
                     s[i] == '\r')) {
        i++;
        save_space = true;
    }
    if (i >= n)
        return false;
    char open = s[i];
    char close = open == '<' ? '>' : (open == '"' ? '"' : 0);
    if (!close)
        return false;
    size_t j = i + 1;
    while (j < n && s[j] != close && s[j] != '\n')
        j++;
    if (j >= n || s[j] != close) {
        /* Unterminated: report it and hand back what was written so the
           caller fails with a single follow-up error. */
        if (lx->diag)
            diag_report(lx->diag, ERR_UNTERMINATED_HEADER, loc_at(lx, i));
        lx->at_bol = save_bol;
        lx->has_space = save_space;
        tok_start(lx, out, TK_HEADER_NAME, i);
        out->text = intern(lx->intern, s + i, j - i);
        out->len = (uint32_t)(j - i);
        lx->pos = j;
        return true;
    }
    lx->at_bol = save_bol;
    lx->has_space = save_space;
    tok_start(lx, out, TK_HEADER_NAME, i);
    out->text = intern(lx->intern, s + i, j + 1 - i);
    out->len = (uint32_t)(j + 1 - i);
    lx->pos = j + 1;
    return true;
}

/* ---- literal conversion ---- */

/* Decodes one character of a literal at s[i]. On success sets *cp and *adv;
   *is_ucn tells whether the character came from \u or \U. */
static bool decode_char(Diag *diag, SrcLoc loc, const char *s, size_t n, size_t i,
                        uint32_t *cp, size_t *adv, bool *is_ucn)
{
    *is_ucn = false;
    if (s[i] != '\\') {
        *cp = (unsigned char)s[i];
        *adv = 1;
        return true;
    }
    if (i + 1 >= n) {
        if (diag)
            diag_report(diag, ERR_BAD_ESCAPE, loc, '\\');
        *cp = '\\';
        *adv = 1;
        return false;
    }
    char c = s[i + 1];
    *adv = 2;
    switch (c) {
    case 'a':
        *cp = 7;
        return true;
    case 'b':
        *cp = 8;
        return true;
    case 'f':
        *cp = 12;
        return true;
    case 'n':
        *cp = 10;
        return true;
    case 'r':
        *cp = 13;
        return true;
    case 't':
        *cp = 9;
        return true;
    case 'v':
        *cp = 11;
        return true;
    case '\\':
    case '\'':
    case '"':
    case '?':
        *cp = (unsigned char)c;
        return true;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7': {
        uint32_t v = 0;
        size_t k = 0;
        while (k < 3 && i + 1 + k < n && s[i + 1 + k] >= '0' && s[i + 1 + k] <= '7') {
            v = v * 8 + (uint32_t)(s[i + 1 + k] - '0');
            k++;
        }
        *cp = v;
        *adv = 1 + k;
        return true;
    }
    case 'x': {
        uint32_t v = 0;
        size_t k = 0;
        while (i + 2 + k < n && hexval((unsigned char)s[i + 2 + k]) >= 0) {
            v = v * 16 + (uint32_t)hexval((unsigned char)s[i + 2 + k]);
            k++;
        }
        if (k == 0) {
            if (diag)
                diag_report(diag, ERR_BAD_HEX_ESCAPE, loc);
            *cp = 'x';
            return false;
        }
        *cp = v;
        *adv = 2 + k;
        return true;
    }
    case 'u':
    case 'U': {
        int want = c == 'u' ? 4 : 8;
        if (i + 2 + (size_t)want > n) {
            if (diag)
                diag_report(diag, ERR_BAD_UCN, loc);
            *cp = 0;
            return false;
        }
        uint32_t v = 0;
        for (int k = 0; k < want; k++) {
            int h = hexval((unsigned char)s[i + 2 + (size_t)k]);
            if (h < 0) {
                if (diag)
                    diag_report(diag, ERR_BAD_UCN, loc);
                *cp = 0;
                return false;
            }
            v = v * 16 + (uint32_t)h;
        }
        *cp = v;
        *adv = 2 + (size_t)want;
        *is_ucn = true;
        return true;
    }
    default:
        if (diag)
            diag_report(diag, ERR_BAD_ESCAPE, loc, c);
        *cp = (unsigned char)c;
        return false;
    }
}

static bool cp_in_range(Diag *diag, SrcLoc loc, uint32_t cp, bool wide)
{
    if (wide) {
        if (cp > 0x7fffffffu) {
            if (diag)
                diag_report(diag, ERR_ESCAPE_RANGE, loc);
            return false;
        }
        return true;
    }
    if (cp > 0xff) {
        if (diag)
            diag_report(diag, ERR_ESCAPE_RANGE, loc);
        return false;
    }
    return true;
}

static bool ucn_valid(Diag *diag, SrcLoc loc, uint32_t cp)
{
    if (cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) {
        if (diag)
            diag_report(diag, ERR_ESCAPE_RANGE, loc);
        return false;
    }
    return true;
}

/* Encodes cp as UTF-8 into buf (at least 4 bytes) and returns the length. */
static size_t utf8_encode_buf(char *buf, uint32_t cp)
{
    if (cp < 0x80) {
        buf[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        buf[0] = (char)(0xc0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp < 0x10000) {
        buf[0] = (char)(0xe0 | (cp >> 12));
        buf[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
        buf[2] = (char)(0x80 | (cp & 0x3f));
        return 3;
    }
    buf[0] = (char)(0xf0 | (cp >> 18));
    buf[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
    buf[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
    buf[3] = (char)(0x80 | (cp & 0x3f));
    return 4;
}

static void utf8_encode(StrBuf *sb, uint32_t cp)
{
    char buf[4];
    size_t n = utf8_encode_buf(buf, cp);
    sb_write(sb, buf, n);
}

static void put_le32(StrBuf *sb, uint32_t v)
{
    sb_putc(sb, (char)(v & 0xff));
    sb_putc(sb, (char)((v >> 8) & 0xff));
    sb_putc(sb, (char)((v >> 16) & 0xff));
    sb_putc(sb, (char)((v >> 24) & 0xff));
}

/* Iterates the characters of a literal body, calling back for each. */
typedef struct LitIter {
    const char *s;
    size_t      n;
    size_t      i;
} LitIter;

static bool lit_next(Diag *diag, SrcLoc loc, LitIter *it, uint32_t *cp, bool *is_ucn)
{
    if (it->i >= it->n)
        return false;
    size_t adv = 1;
    bool ok = decode_char(diag, loc, it->s, it->n, it->i, cp, &adv, is_ucn);
    it->i += adv;
    return ok;
}

static uint64_t double_bits(double d)
{
    uint64_t u;
    memcpy(&u, &d, sizeof u);
    return u;
}

static uint64_t float_bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

typedef struct IntCand {
    LitKind  kind;
    uint64_t max;
} IntCand;

static const IntCand cand_uint[] = { { LIT_UINT, 0xffffffffULL }, { 0, 0 } };
static const IntCand cand_ulong[] = { { LIT_ULONG, 0xffffffffffffffffULL }, { 0, 0 } };
static const IntCand cand_llong[] = { { LIT_LLONG, 0x7fffffffffffffffULL }, { 0, 0 } };
static const IntCand cand_ullong[] = { { LIT_ULLONG, 0xffffffffffffffffULL }, { 0, 0 } };

static const IntCand *int_candidates(bool decimal, bool is_unsigned, int longs)
{
    static const IntCand dec_none[] = { { LIT_INT, 0x7fffffffULL },
                                        { LIT_LONG, 0x7fffffffffffffffULL },
                                        { LIT_LLONG, 0x7fffffffffffffffULL },
                                        { 0, 0 } };
    static const IntCand dec_u[] = { { LIT_UINT, 0xffffffffULL },
                                     { LIT_ULONG, 0xffffffffffffffffULL },
                                     { LIT_ULLONG, 0xffffffffffffffffULL },
                                     { 0, 0 } };
    static const IntCand dec_l[] = { { LIT_LONG, 0x7fffffffffffffffULL },
                                     { LIT_LLONG, 0x7fffffffffffffffULL },
                                     { 0, 0 } };
    static const IntCand dec_ul[] = { { LIT_ULONG, 0xffffffffffffffffULL },
                                      { LIT_ULLONG, 0xffffffffffffffffULL },
                                      { 0, 0 } };
    static const IntCand oct_none[] = { { LIT_INT, 0x7fffffffULL },
                                        { LIT_UINT, 0xffffffffULL },
                                        { LIT_LONG, 0x7fffffffffffffffULL },
                                        { LIT_ULONG, 0xffffffffffffffffULL },
                                        { LIT_LLONG, 0x7fffffffffffffffULL },
                                        { LIT_ULLONG, 0xffffffffffffffffULL },
                                        { 0, 0 } };
    static const IntCand oct_l[] = { { LIT_LONG, 0x7fffffffffffffffULL },
                                     { LIT_ULONG, 0xffffffffffffffffULL },
                                     { LIT_LLONG, 0x7fffffffffffffffULL },
                                     { LIT_ULLONG, 0xffffffffffffffffULL },
                                     { 0, 0 } };
    static const IntCand oct_ll[] = { { LIT_LLONG, 0x7fffffffffffffffULL },
                                      { LIT_ULLONG, 0xffffffffffffffffULL },
                                      { 0, 0 } };
    if (decimal) {
        if (is_unsigned)
            return longs == 0 ? dec_u : (longs == 1 ? dec_ul : cand_ullong);
        return longs == 0 ? dec_none : (longs == 1 ? dec_l : cand_llong);
    }
    if (is_unsigned)
        return longs == 0 ? cand_uint : (longs == 1 ? cand_ulong : cand_ullong);
    return longs == 0 ? oct_none : (longs == 1 ? oct_l : oct_ll);
}

bool lex_number_value(Diag *diag, const Token *pp, uint64_t *bits, LitKind *kind)
{
    const char *s = pp->text;
    size_t n = pp->len;
    if (n == 0) {
        if (diag)
            diag_report(diag, ERR_BAD_NUMBER, pp->loc, s);
        *bits = 0;
        *kind = LIT_INT;
        return false;
    }
    bool is_hex = n >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    bool has_dot = memchr(s, '.', n) != NULL;
    bool has_exp = false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (is_hex ? (c == 'p' || c == 'P') : (c == 'e' || c == 'E'))
            has_exp = true;
    }

    if (has_dot || has_exp) {
        size_t end = n;
        LitKind k = LIT_DOUBLE;
        char last = s[n - 1];
        if (last == 'f' || last == 'F') {
            k = LIT_FLOAT;
            end--;
        } else if (last == 'l' || last == 'L') {
            k = LIT_LDOUBLE;
            end--;
        }
        char stackbuf[128];
        char *p = stackbuf;
        if (end >= sizeof stackbuf)
            p = (char *)malloc(end + 1);
        if (!p) {
            *bits = 0;
            *kind = LIT_DOUBLE;
            return false;
        }
        memcpy(p, s, end);
        p[end] = '\0';
        char *ep = NULL;
        double d = strtod(p, &ep);
        bool bad = ep != p + end;
        if (p != stackbuf)
            free(p);
        if (bad) {
            if (diag)
                diag_report(diag, ERR_BAD_NUMBER, pp->loc, s);
            *bits = 0;
            *kind = LIT_DOUBLE;
            return false;
        }
        if (d - d != 0.0)
            if (diag)
                diag_report(diag, WARN_FLOAT_RANGE, pp->loc, s);
        *bits = k == LIT_FLOAT ? float_bits((float)d) : double_bits(d);
        *kind = k;
        return true;
    }

    /* integer constant */
    unsigned base = is_hex ? 16u : (s[0] == '0' && n > 1 ? 8u : 10u);
    size_t i = is_hex ? 2 : 0;
    uint64_t v = 0;
    bool overflow = false;
    size_t digits = 0;
    for (; i < n; i++) {
        int d = hexval((unsigned char)s[i]);
        if (d < 0 || (unsigned)d >= base)
            break;
        if (v > (UINT64_MAX - (uint64_t)d) / base)
            overflow = true;
        v = v * base + (uint64_t)d;
        digits++;
    }
    bool is_unsigned = false;
    int longs = 0;
    bool suffix_ok = true;
    for (; i < n && suffix_ok; i++) {
        char c = s[i];
        if (c == 'u' || c == 'U') {
            if (is_unsigned)
                suffix_ok = false;
            is_unsigned = true;
        } else if (c == 'l' || c == 'L') {
            if (longs != 0)
                suffix_ok = false;
            else if (i + 1 < n && s[i + 1] == c) {
                longs = 2;
                i++;
            } else {
                longs = 1;
            }
        } else {
            suffix_ok = false;
        }
    }
    if (digits == 0 || !suffix_ok) {
        if (diag)
            diag_report(diag, ERR_BAD_NUMBER, pp->loc, s);
        *bits = 0;
        *kind = LIT_INT;
        return false;
    }
    if (overflow) {
        if (diag)
            diag_report(diag, ERR_INT_TOO_LARGE, pp->loc, s);
        *bits = 0;
        *kind = LIT_ULLONG;
        return false;
    }
    const IntCand *cands = int_candidates(base == 10, is_unsigned, longs);
    LitKind k = cands[0].kind;
    bool found = false;
    for (const IntCand *c = cands; c->kind != 0; c++) {
        if (v <= c->max) {
            k = c->kind;
            found = true;
            break;
        }
    }
    if (!found) {
        /* No type in the constant's list can represent it. */
        if (diag)
            diag_report(diag, ERR_INT_TOO_LARGE, pp->loc, s);
        *bits = v;
        *kind = LIT_ULLONG;
        return false;
    }
    *bits = v;
    *kind = k;
    return true;
}

bool lex_char_value(Diag *diag, const Token *pp, int64_t *value, bool *wide)
{
    bool w = (pp->flags & TF_WIDE) != 0;
    *wide = w;
    size_t skip = w ? 2 : 1;
    if (pp->len < skip + 1) {
        if (diag)
            diag_report(diag, ERR_EMPTY_CHAR, pp->loc);
        *value = 0;
        return false;
    }
    LitIter it = { pp->text + skip, pp->len - skip - 1, 0 };
    if (it.n == 0) {
        if (diag)
            diag_report(diag, ERR_EMPTY_CHAR, pp->loc);
        *value = 0;
        return false;
    }
    uint32_t cp;
    bool is_ucn;
    bool ok = true;
    int64_t packed = 0;
    int count = 0;
    while (it.i < it.n) {
        if (!lit_next(diag, pp->loc, &it, &cp, &is_ucn))
            ok = false;
        if (is_ucn && !ucn_valid(diag, pp->loc, cp))
            ok = false;
        if (w) {
            if (!cp_in_range(diag, pp->loc, cp, true))
                ok = false;
            if (count > 0) {
                if (diag)
                    diag_report(diag, ERR_WIDE_MULTICHAR, pp->loc);
                ok = false;
            }
            packed = (int32_t)cp;
            count++;
        } else {
            if (is_ucn) {
                /* UCNs in a narrow character constant are encoded as UTF-8
                   and packed like a multi-character constant. */
                char tmp[4];
                size_t k = utf8_encode_buf(tmp, cp);
                for (size_t b = 0; b < k; b++) {
                    packed = (packed << 8) | (unsigned char)tmp[b];
                    count++;
                }
            } else {
                if (!cp_in_range(diag, pp->loc, cp, false))
                    ok = false;
                packed = (packed << 8) | (int64_t)(cp & 0xff);
                count++;
            }
        }
    }
    if (count == 0) {
        if (diag)
            diag_report(diag, ERR_EMPTY_CHAR, pp->loc);
        *value = 0;
        return false;
    }
    if (!w) {
        if (count > 1) {
            if (diag)
                diag_report(diag, WARN_MULTICHAR, pp->loc);
            packed = (int32_t)packed;
        } else {
            packed = (int8_t)(packed & 0xff);
        }
    }
    *value = packed;
    return ok;
}

bool lex_string_value(Diag *diag, const Token *pp, StrBuf *out, bool *wide)
{
    bool w = (pp->flags & TF_WIDE) != 0;
    *wide = w;
    size_t skip = w ? 2 : 1;
    if (pp->len < skip + 1)
        return false;
    LitIter it = { pp->text + skip, pp->len - skip - 1, 0 };
    bool ok = true;
    uint32_t cp;
    bool is_ucn;
    while (it.i < it.n) {
        if (!lit_next(diag, pp->loc, &it, &cp, &is_ucn))
            ok = false;
        if (is_ucn && !ucn_valid(diag, pp->loc, cp))
            ok = false;
        if (w) {
            if (!cp_in_range(diag, pp->loc, cp, true))
                ok = false;
            put_le32(out, cp);
        } else if (is_ucn) {
            utf8_encode(out, cp);
        } else {
            if (!cp_in_range(diag, pp->loc, cp, false))
                ok = false;
            sb_putc(out, (char)(cp & 0xff));
        }
    }
    return ok;
}

Token *lex_convert(Arena *arena, Diag *diag, Token *pp, size_t n, size_t *n_out)
{
    Vec out;
    vec_init(&out, arena, sizeof(Token));
    SrcLoc last_loc = SRC_LOC_NONE;
    for (size_t i = 0; i < n;) {
        Token t = pp[i];
        switch (t.kind) {
        case TK_COMMENT:
        case TK_EOF:
            i++;
            continue;
        case TK_IDENT:
            t.id = (uint16_t)keyword_lookup(t.text, t.len);
            break;
        case TK_NUMBER: {
            uint64_t bits = 0;
            LitKind k = LIT_INT;
            lex_number_value(diag, &t, &bits, &k);
            t.v.num = bits;
            t.lit = (uint8_t)k;
            break;
        }
        case TK_CHAR: {
            int64_t v = 0;
            bool w = false;
            lex_char_value(diag, &t, &v, &w);
            t.v.chr = v;
            t.lit = (uint8_t)(w ? LIT_WCHAR : LIT_CHAR);
            break;
        }
        case TK_STRING: {
            StrBuf sb;
            sb_init(&sb, arena);
            bool wide = false;
            size_t j = i;
            while (j < n && pp[j].kind == TK_STRING) {
                bool w = false;
                lex_string_value(diag, &pp[j], &sb, &w);
                if (j == i)
                    wide = w;
                else if (w != wide)
                    if (diag)
                        diag_report(diag, ERR_STRING_MIX, pp[j].loc);
                j++;
            }
            if (wide)
                put_le32(&sb, 0);
            else
                sb_putc(&sb, '\0');
            Token st = pp[i];
            st.flags |= (uint16_t)(wide ? TF_WIDE : 0);
            st.v.str.data = sb.data ? sb.data : "";
            st.v.str.len = (uint32_t)sb.len;
            st.lit = (uint8_t)(wide ? LIT_WCHAR : LIT_CHAR);
            last_loc = st.loc;
            vec_push_val(&out, Token, st);
            i = j;
            continue;
        }
        case TK_OTHER:
            if (diag)
                diag_report(diag, ERR_STRAY_CHAR, t.loc, t.text[0]);
            break;
        default:
            break;
        }
        last_loc = t.loc;
        vec_push_val(&out, Token, t);
        i++;
    }
    Token eof;
    memset(&eof, 0, sizeof eof);
    eof.kind = TK_EOF;
    eof.text = "";
    eof.loc = last_loc;
    eof.exp_loc = last_loc;
    vec_push_val(&out, Token, eof);
    *n_out = vec_len(&out);
    return vec_data(&out, Token);
}

bool lex_one(Arena *arena, InternTable *intern, Diag *diag, const char *s,
             size_t len, Token *out)
{
    uint32_t zero = 0;
    SrcFile tmp;
    memset(&tmp, 0, sizeof tmp);
    tmp.id = 0;
    tmp.display = "<paste>";
    tmp.data = (char *)s;
    tmp.size = len;
    tmp.line_starts = &zero;
    tmp.nlines = 1;
    tmp.prepared = false;

    Lexer lx;
    lex_init(&lx, &tmp, arena, intern, diag);
    Token t1, t2;
    if (!lex_next(&lx, &t1) || t1.kind == TK_EOF)
        return false;
    if (lex_next(&lx, &t2) && t2.kind != TK_EOF)
        return false;
    *out = t1;
    return true;
}
