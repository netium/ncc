#include "cpp/cpp.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lex/lexer.h"
#include "platform/platform.h"
#include "util/strbuf.h"

#define CPP_MAX_INCLUDE_DEPTH 200
#define CPP_EXPAND_BUDGET     1000000L

enum { MB_NONE = 0, MB_FILE, MB_LINE };
enum { IS_FILE = 0, IS_TOKENS = 1 };

typedef struct Macro {
    const char *name;
    bool        is_func;
    bool        is_variadic;
    Vec         params; /* const char * */
    Token      *body;
    size_t      body_len;
    int         builtin;
} Macro;

typedef struct InputSrc {
    int    kind;
    Lexer  lex;
    Token  pushback;
    bool   has_pushback;
    Token *toks;
    size_t n;
    size_t i;
} InputSrc;

typedef struct Cond {
    bool   active;
    bool   was_taken;
    bool   in_else;
    bool   parent_active;
    SrcLoc loc;
} Cond;

typedef struct MarkerEvent {
    size_t   index;   /* index in the output token array */
    bool     entering;
    uint32_t file_id; /* the file being entered or left */
} MarkerEvent;

typedef struct Arg {
    Token  *raw;
    size_t  raw_n;
    Token  *exp;
    size_t  exp_n;
} Arg;

struct Cpp {
    CompilerContext *ctx;
    Arena           *arena;
    InternTable     *intern;
    Diag            *diag;
    SrcMgr          *src;
    HashMap          macros;           /* name -> Macro *, NULL when undefined */
    Vec              macro_order;      /* Macro * */
    Vec              include_dirs;     /* IncludeDir */
    Vec              open_files;       /* const char * */
    Vec              pre_includes;     /* const char * */
    HashMap          pragma_once;      /* path -> path */
    Vec              stack;            /* InputSrc */
    Vec              conds;            /* Cond */
    Vec              events;           /* MarkerEvent */
    Vec              pending_comments; /* Token */
    size_t          *out_len;          /* output length, for marker events */
    uint32_t         main_file_id;
    bool             keep_comments;
    bool             trigraphs;
    const char      *sys_include_dir;
    long             budget;
    long             budget_limit;
};

/* ---- construction ---- */

Cpp *cpp_create(CompilerContext *ctx, const CppOptions *opts)
{
    Cpp *cpp = (Cpp *)arena_alloc(ctx->arena, sizeof(Cpp), 8);
    cpp->ctx = ctx;
    cpp->arena = ctx->arena;
    cpp->intern = &ctx->intern;
    cpp->diag = &ctx->diag;
    cpp->src = &ctx->src;
    map_init(&cpp->macros, ctx->arena, false);
    vec_init(&cpp->macro_order, ctx->arena, sizeof(Macro *));
    vec_init(&cpp->include_dirs, ctx->arena, sizeof(IncludeDir));
    vec_init(&cpp->open_files, ctx->arena, sizeof(const char *));
    vec_init(&cpp->pre_includes, ctx->arena, sizeof(const char *));
    map_init(&cpp->pragma_once, ctx->arena, true);
    vec_init(&cpp->stack, ctx->arena, sizeof(InputSrc));
    vec_init(&cpp->conds, ctx->arena, sizeof(Cond));
    vec_init(&cpp->events, ctx->arena, sizeof(MarkerEvent));
    vec_init(&cpp->pending_comments, ctx->arena, sizeof(Token));
    cpp->out_len = NULL;
    cpp->main_file_id = 0;
    cpp->keep_comments = opts ? opts->keep_comments : false;
    cpp->trigraphs = opts ? opts->trigraphs : true;
    cpp->sys_include_dir = opts ? opts->sys_include_dir : NULL;
    cpp->budget = CPP_EXPAND_BUDGET;
    cpp->budget_limit = CPP_EXPAND_BUDGET;
    if (opts) {
        for (size_t i = 0; i < vec_len(&opts->include_dirs); i++)
            vec_push_val(&cpp->include_dirs, IncludeDir,
                         vec_get(&opts->include_dirs, IncludeDir, i));
        for (size_t i = 0; i < vec_len(&opts->pre_includes); i++)
            vec_push_val(&cpp->pre_includes, const char *,
                         vec_get(&opts->pre_includes, const char *, i));
    }
    return cpp;
}

bool cpp_add_include_dir(Cpp *cpp, const char *dir, IncludeKind kind)
{
    IncludeDir d;
    d.path = arena_strdup(cpp->arena, dir);
    d.kind = kind;
    vec_push_val(&cpp->include_dirs, IncludeDir, d);
    return true;
}

Diag *cpp_diag(Cpp *cpp)
{
    return cpp->diag;
}

void cpp_set_expand_budget(Cpp *cpp, long tokens)
{
    cpp->budget = tokens;
    cpp->budget_limit = tokens;
}

/* ---- input stack ---- */

static InputSrc *cpp_top(Cpp *cpp)
{
    if (vec_len(&cpp->stack) == 0)
        return NULL;
    return &vec_data(&cpp->stack, InputSrc)[vec_len(&cpp->stack) - 1];
}

static void cpp_record_event(Cpp *cpp, bool entering, uint32_t file_id)
{
    if (!cpp->out_len)
        return;
    MarkerEvent *e = (MarkerEvent *)vec_push(&cpp->events);
    e->index = *cpp->out_len;
    e->entering = entering;
    e->file_id = file_id;
}

static void cpp_push_tokens(Cpp *cpp, Token *toks, size_t n)
{
    if (n == 0)
        return;
    InputSrc *s = (InputSrc *)vec_push(&cpp->stack);
    memset(s, 0, sizeof *s);
    s->kind = IS_TOKENS;
    s->toks = toks;
    s->n = n;
    s->i = 0;
}

static void cpp_push_file(Cpp *cpp, uint32_t file_id)
{
    SrcFile *f = src_file(cpp->src, file_id);
    src_prepare(f, cpp->arena, cpp->trigraphs);
    if (f->size > 0 && f->data[f->size - 1] != '\n') {
        SrcLoc loc;
        loc.file = file_id;
        loc.off = (uint32_t)f->clean_len;
        diag_report(cpp->diag, WARN_CPP_NO_NEWLINE, loc);
    }
    bool is_include = vec_len(&cpp->stack) > 0;
    InputSrc *s = (InputSrc *)vec_push(&cpp->stack);
    memset(s, 0, sizeof *s);
    s->kind = IS_FILE;
    lex_init(&s->lex, f, cpp->arena, cpp->intern, cpp->diag);
    s->lex.emit_comments = cpp->keep_comments;
    if (is_include)
        cpp_record_event(cpp, true, file_id);
}

/* Next token from the input stack, without directive processing. */
static bool cpp_raw_token(Cpp *cpp, Token *out)
{
    while (vec_len(&cpp->stack) > 0) {
        InputSrc *s = cpp_top(cpp);
        if (s->kind == IS_FILE) {
            if (s->has_pushback) {
                *out = s->pushback;
                s->has_pushback = false;
                return true;
            }
            if (lex_next(&s->lex, out))
                return true;
            cpp->stack.len--;
            cpp_record_event(cpp, false, s->lex.file->id);
            continue;
        }
        if (s->i < s->n) {
            *out = s->toks[s->i++];
            return true;
        }
        cpp->stack.len--;
    }
    return false;
}

static void cpp_unread(Cpp *cpp, Token t)
{
    InputSrc *s = cpp_top(cpp);
    if (!s || s->kind != IS_FILE) {
        diag_report(cpp->diag, ERR_INTERNAL, t.loc, "pushback outside a file");
        return;
    }
    if (s->has_pushback) {
        diag_report(cpp->diag, ERR_INTERNAL, t.loc, "pushback overflow");
        return;
    }
    s->pushback = t;
    s->has_pushback = true;
}

/* Reads the rest of the current directive line. */
static void cpp_read_line(Cpp *cpp, Vec *out)
{
    Token t;
    while (cpp_raw_token(cpp, &t)) {
        if (t.flags & TF_BOL) {
            cpp_unread(cpp, t);
            return;
        }
        if (t.kind == TK_COMMENT)
            continue;
        vec_push_val(out, Token, t);
    }
}

static void cpp_skip_rest_of_line(Cpp *cpp)
{
    Token t;
    while (cpp_raw_token(cpp, &t)) {
        if (t.flags & TF_BOL) {
            cpp_unread(cpp, t);
            return;
        }
    }
}

/* Looks at the next token without consuming it. Directives are not
   processed and an include boundary stops the search, so a macro invocation
   can never span them. */
static bool cpp_peek_raw(Cpp *cpp, Token *out)
{
    while (vec_len(&cpp->stack) > 0) {
        InputSrc *s = cpp_top(cpp);
        if (s->kind == IS_FILE) {
            if (s->has_pushback) {
                if (s->pushback.kind == TK_COMMENT) {
                    vec_push_val(&cpp->pending_comments, Token, s->pushback);
                    s->has_pushback = false;
                    continue;
                }
                *out = s->pushback;
                return true;
            }
            Token t;
            if (!lex_next(&s->lex, &t))
                return false;
            if (t.kind == TK_COMMENT) {
                vec_push_val(&cpp->pending_comments, Token, t);
                continue;
            }
            s->pushback = t;
            s->has_pushback = true;
            *out = t;
            return true;
        }
        if (s->i < s->n) {
            *out = s->toks[s->i];
            return true;
        }
        cpp->stack.len--;
    }
    return false;
}

static void cpp_lex_string(Cpp *cpp, const char *s, size_t len, Vec *out)
{
    uint32_t id = src_add_buffer(cpp->src, "<command line>", s, len);
    SrcFile *f = src_file(cpp->src, id);
    src_prepare(f, cpp->arena, cpp->trigraphs);
    Lexer lx;
    lex_init(&lx, f, cpp->arena, cpp->intern, cpp->diag);
    Token t;
    while (lex_next(&lx, &t)) {
        if (t.kind == TK_COMMENT)
            continue;
        vec_push_val(out, Token, t);
    }
}

/* ---- macro table ---- */

static bool macro_same(const Macro *a, const Macro *b)
{
    if (a->is_func != b->is_func || a->is_variadic != b->is_variadic)
        return false;
    if (a->builtin != b->builtin || a->body_len != b->body_len)
        return false;
    if (a->is_func) {
        if (vec_len(&a->params) != vec_len(&b->params))
            return false;
        for (size_t i = 0; i < vec_len(&a->params); i++)
            if (vec_get(&a->params, const char *, i) !=
                vec_get(&b->params, const char *, i))
                return false;
    }
    for (size_t i = 0; i < a->body_len; i++) {
        const Token *x = &a->body[i];
        const Token *y = &b->body[i];
        if (x->kind != y->kind || x->len != y->len)
            return false;
        if (memcmp(x->text, y->text, x->len) != 0)
            return false;
        if ((x->flags & TF_SPACE) != (y->flags & TF_SPACE))
            return false;
    }
    return true;
}

static bool cpp_define_macro(Cpp *cpp, const char *name, Token *body, size_t body_n,
                             bool is_func, Vec *params, bool variadic, SrcLoc loc)
{
    Macro *old = (Macro *)map_get(&cpp->macros, name);
    Macro *m = (Macro *)arena_alloc(cpp->arena, sizeof(Macro), 8);
    m->name = name;
    m->is_func = is_func;
    m->is_variadic = variadic;
    m->body = body;
    m->body_len = body_n;
    m->builtin = MB_NONE;
    if (params)
        m->params = *params;
    else
        vec_init(&m->params, cpp->arena, sizeof(const char *));
    if (old && !macro_same(old, m))
        diag_report(cpp->diag, WARN_CPP_REDEFINE, loc, name);
    map_put(&cpp->macros, name, m);
    if (!old)
        vec_push_val(&cpp->macro_order, Macro *, m);
    return true;
}

static void cpp_define_builtin(Cpp *cpp, const char *name, int builtin)
{
    Macro *m = (Macro *)arena_alloc(cpp->arena, sizeof(Macro), 8);
    m->name = intern_cstr(cpp->intern, name);
    m->is_func = false;
    m->is_variadic = false;
    vec_init(&m->params, cpp->arena, sizeof(const char *));
    m->body = NULL;
    m->body_len = 0;
    m->builtin = builtin;
    map_put(&cpp->macros, m->name, m);
    vec_push_val(&cpp->macro_order, Macro *, m);
}

/* Parses "NAME", "NAME=VALUE" or "NAME(params)=VALUE". */
static bool cpp_define_text(Cpp *cpp, const char *text, bool from_cmdline)
{
    Vec toks;
    vec_init(&toks, cpp->arena, sizeof(Token));
    cpp_lex_string(cpp, text, strlen(text), &toks);
    if (vec_len(&toks) == 0 || vec_get(&toks, Token, 0).kind != TK_IDENT) {
        diag_report(cpp->diag, ERR_CPP_MACRO_NAME, SRC_LOC_NONE);
        return false;
    }
    Token name = vec_get(&toks, Token, 0);
    size_t len = vec_len(&toks);
    size_t i = 1;
    bool is_func = false, variadic = false;
    Vec params;
    vec_init(&params, cpp->arena, sizeof(const char *));

    if (i < len && token_is(&vec_get(&toks, Token, i), P_LPAREN) &&
        !(vec_get(&toks, Token, i).flags & TF_SPACE)) {
        is_func = true;
        i++;
        for (;;) {
            if (i >= len) {
                diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, name.loc);
                return false;
            }
            Token *t = &vec_get(&toks, Token, i);
            if (token_is(t, P_RPAREN)) {
                i++;
                break;
            }
            if (token_is(t, P_ELLIPSIS)) {
                variadic = true;
                vec_push_val(&params, const char *,
                             intern_cstr(cpp->intern, "__VA_ARGS__"));
                i++;
                if (i >= len || !token_is(&vec_get(&toks, Token, i), P_RPAREN)) {
                    diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, name.loc);
                    return false;
                }
                i++;
                break;
            }
            if (t->kind != TK_IDENT) {
                diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, name.loc);
                return false;
            }
            for (size_t k = 0; k < vec_len(&params); k++)
                if (vec_get(&params, const char *, k) == t->text) {
                    diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, name.loc);
                    return false;
                }
            vec_push_val(&params, const char *, t->text);
            i++;
            if (i < len && token_is(&vec_get(&toks, Token, i), P_COMMA)) {
                i++;
                continue;
            }
            if (i < len && token_is(&vec_get(&toks, Token, i), P_RPAREN)) {
                i++;
                break;
            }
            diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, name.loc);
            return false;
        }
        if (i < len && token_is(&vec_get(&toks, Token, i), P_ASSIGN))
            i++;
    } else if (i < len && token_is(&vec_get(&toks, Token, i), P_ASSIGN)) {
        i++;
    }

    Vec body;
    vec_init(&body, cpp->arena, sizeof(Token));
    if (!is_func && i == 1 && from_cmdline) {
        /* -D NAME without a value defines it as 1 */
        Token one = name;
        one.kind = TK_NUMBER;
        one.id = 0;
        one.text = intern_cstr(cpp->intern, "1");
        one.len = 1;
        one.flags = 0;
        vec_push_val(&body, Token, one);
    } else {
        for (; i < len; i++)
            vec_push_val(&body, Token, vec_get(&toks, Token, i));
    }
    if (vec_len(&body) > 0)
        vec_data(&body, Token)[0].flags &= (uint16_t)~(TF_SPACE | TF_BOL);
    return cpp_define_macro(cpp, name.text, vec_data(&body, Token), vec_len(&body),
                            is_func, &params, variadic, name.loc);
}

bool cpp_add_define(Cpp *cpp, const char *text)
{
    return cpp_define_text(cpp, text, true);
}

bool cpp_add_undef(Cpp *cpp, const char *name)
{
    const char *n = intern_cstr(cpp->intern, name);
    map_put(&cpp->macros, n, NULL);
    return true;
}

static const char *const predefined_macros[] = {
    "__STDC__=1",
    "__STDC_VERSION__=199901L",
    "__STDC_HOSTED__=1",
    "__STDC_NO_COMPLEX__=1",
    "__APPLE__=1",
    "__MACH__=1",
    "__DARWIN__=1",
    "__x86_64__=1",
    "__amd64__=1",
    "__LP64__=1",
    "_LP64=1",
    "__CHAR_BIT__=8",
    "__SIZEOF_SHORT__=2",
    "__SIZEOF_INT__=4",
    "__SIZEOF_LONG__=8",
    "__SIZEOF_LONG_LONG__=8",
    "__SIZEOF_POINTER__=8",
    "__SIZEOF_FLOAT__=4",
    "__SIZEOF_DOUBLE__=8",
    "__SIZEOF_LONG_DOUBLE__=8",
    "__SIZEOF_SIZE_T__=8",
    "__SIZEOF_PTRDIFF_T__=8",
    "__SIZEOF_WCHAR_T__=4",
    "__SCHAR_MAX__=127",
    "__SHRT_MAX__=32767",
    "__INT_MAX__=2147483647",
    "__LONG_MAX__=9223372036854775807L",
    "__LONG_LONG_MAX__=9223372036854775807LL",
    "__WCHAR_MAX__=2147483647",
    "__SIZE_MAX__=18446744073709551615UL",
    "__PTRDIFF_MAX__=9223372036854775807L",
    "__INTMAX_MAX__=9223372036854775807LL",
    "__UINTMAX_MAX__=18446744073709551615ULL",
    "__WCHAR_TYPE__=int",
    "__SIZE_TYPE__=unsigned long",
    "__PTRDIFF_TYPE__=long",
    "__INTPTR_TYPE__=long",
    "__UINTPTR_TYPE__=unsigned long",
    "__INTMAX_TYPE__=long long",
    "__UINTMAX_TYPE__=unsigned long long",
    "__ORDER_LITTLE_ENDIAN__=1234",
    "__ORDER_BIG_ENDIAN__=4321",
    "__BYTE_ORDER__=1234",
    NULL
};

bool cpp_add_predefined(Cpp *cpp)
{
    for (size_t i = 0; predefined_macros[i]; i++)
        cpp_define_text(cpp, predefined_macros[i], false);

    cpp_define_builtin(cpp, "__FILE__", MB_FILE);
    cpp_define_builtin(cpp, "__LINE__", MB_LINE);

    static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (tm) {
        char buf[64];
        snprintf(buf, sizeof buf, "__DATE__=\"%s %2d %d\"", months[tm->tm_mon],
                 tm->tm_mday, tm->tm_year + 1900);
        cpp_define_text(cpp, buf, false);
        snprintf(buf, sizeof buf, "__TIME__=\"%02d:%02d:%02d\"", tm->tm_hour,
                 tm->tm_min, tm->tm_sec);
        cpp_define_text(cpp, buf, false);
    }
    return true;
}

/* ---- macro expansion ---- */

static int cpp_find_param(const Vec *params, const Token *t)
{
    if (t->kind != TK_IDENT)
        return -1;
    for (size_t i = 0; i < vec_len(params); i++)
        if (vec_get(params, const char *, i) == t->text)
            return (int)i;
    return -1;
}

static int cpp_param_index(const Macro *m, const Token *t)
{
    return m->is_func ? cpp_find_param(&m->params, t) : -1;
}

static Token cpp_stringize(Cpp *cpp, const Token *toks, size_t n, const Token *hash_tok)
{
    StrBuf sb;
    sb_init(&sb, cpp->arena);
    sb_putc(&sb, '"');
    for (size_t i = 0; i < n; i++) {
        if (i > 0 && (toks[i].flags & TF_SPACE))
            sb_putc(&sb, ' ');
        if (toks[i].kind == TK_STRING || toks[i].kind == TK_CHAR) {
            for (size_t k = 0; k < toks[i].len; k++) {
                char c = toks[i].text[k];
                if (c == '"' || c == '\\')
                    sb_putc(&sb, '\\');
                sb_putc(&sb, c);
            }
        } else {
            sb_write(&sb, toks[i].text, toks[i].len);
        }
    }
    /* A stray backslash at the end would escape the closing quote and make
       the result an invalid literal; it is dropped and diagnosed. */
    while (sb.len > 1 && sb.data[sb.len - 1] == '\\') {
        diag_report(cpp->diag, WARN_STRINGIZE_BACKSLASH, hash_tok->loc);
        sb.len--;
    }
    sb_putc(&sb, '"');
    char *text = sb_take(&sb);
    Token t = *hash_tok;
    t.kind = TK_STRING;
    t.id = 0;
    t.text = intern(cpp->intern, text, strlen(text));
    t.len = (uint32_t)strlen(text);
    return t;
}

static Token cpp_paste(Cpp *cpp, const Token *a, const Token *b)
{
    char *s = arena_printf(cpp->arena, "%.*s%.*s", (int)a->len, a->text, (int)b->len,
                           b->text);
    Token t;
    if (!lex_one(cpp->arena, cpp->intern, cpp->diag, s, strlen(s), &t)) {
        diag_report(cpp->diag, ERR_CPP_PASTE, a->loc);
        t = *a;
    }
    t.loc = a->loc;
    t.exp_loc = a->exp_loc;
    t.hs = a->hs;
    t.flags = (uint16_t)((a->flags & (TF_SPACE | TF_BOL)) | TF_PASTED);
    return t;
}

/* Prosser's substitution: #, ## and parameter replacement, then the result
   hide set is added to every token. */
static Token *cpp_subst(Cpp *cpp, Macro *m, Token *name_tok, Vec *args, HideSet *hs,
                        size_t *out_n)
{
    Vec out;
    vec_init(&out, cpp->arena, sizeof(Token));
    Token *body = m->body;
    size_t n = m->body_len;

    for (size_t i = 0; i < n;) {
        Token *t = &body[i];
        if (token_is(t, P_HASH) && m->is_func) {
            int pi = i + 1 < n ? cpp_param_index(m, &body[i + 1]) : -1;
            if (pi >= 0) {
                Arg *a = &vec_get(args, Arg, (size_t)pi);
                Token s = cpp_stringize(cpp, a->raw, a->raw_n, t);
                vec_push_val(&out, Token, s);
                i += 2;
                continue;
            }
            /* Already diagnosed where the macro was defined. */
            i++;
            continue;
        }
        if (token_is(t, P_HASHHASH)) {
            if (vec_len(&out) == 0 || i + 1 >= n) {
                /* Already diagnosed where the macro was defined. */
                i++;
                continue;
            }
            Token *nx = &body[i + 1];
            int pi = cpp_param_index(m, nx);
            Token *rhs = pi >= 0 ? vec_get(args, Arg, (size_t)pi).raw : nx;
            size_t rhs_n = pi >= 0 ? vec_get(args, Arg, (size_t)pi).raw_n : 1;
            if (rhs_n > 0) {
                Token *last = &vec_data(&out, Token)[vec_len(&out) - 1];
                if (last->kind == TK_PLACEMARKER)
                    *last = rhs[0];
                else
                    *last = cpp_paste(cpp, last, &rhs[0]);
                for (size_t k = 1; k < rhs_n; k++)
                    vec_push_val(&out, Token, rhs[k]);
            }
            i += 2;
            continue;
        }
        int pi = cpp_param_index(m, t);
        if (pi >= 0) {
            Arg *a = &vec_get(args, Arg, (size_t)pi);
            bool adjacent = (i + 1 < n && token_is(&body[i + 1], P_HASHHASH)) ||
                            (i > 0 && token_is(&body[i - 1], P_HASHHASH));
            bool lead_space = (t->flags & TF_SPACE) != 0;
            if (adjacent) {
                if (a->raw_n == 0) {
                    Token pm = *t;
                    pm.kind = TK_PLACEMARKER;
                    pm.id = 0;
                    pm.text = "";
                    pm.len = 0;
                    vec_push_val(&out, Token, pm);
                } else {
                    for (size_t k = 0; k < a->raw_n; k++) {
                        Token x = a->raw[k];
                        if (k == 0 && lead_space)
                            x.flags |= TF_SPACE;
                        vec_push_val(&out, Token, x);
                    }
                }
            } else {
                for (size_t k = 0; k < a->exp_n; k++) {
                    Token x = a->exp[k];
                    if (k == 0 && lead_space)
                        x.flags |= TF_SPACE;
                    vec_push_val(&out, Token, x);
                }
            }
            i++;
            continue;
        }
        vec_push_val(&out, Token, *t);
        i++;
    }

    Token *res = (Token *)arena_alloc(cpp->arena, (vec_len(&out) + 1) * sizeof(Token), 8);
    size_t k = 0;
    for (size_t i = 0; i < vec_len(&out); i++) {
        Token t = vec_get(&out, Token, i);
        if (t.kind == TK_PLACEMARKER)
            continue;
        t.hs = hs_union(cpp->arena, t.hs, hs);
        t.flags &= (uint16_t)~TF_BOL;
        if (k == 0) {
            t.flags &= (uint16_t)~(TF_SPACE | TF_BOL);
            t.flags |= (uint16_t)(name_tok->flags & (TF_SPACE | TF_BOL));
        }
        t.flags |= TF_MACRO;
        t.exp_loc = name_tok->exp_loc;
        res[k++] = t;
    }
    *out_n = k;
    return res;
}

static bool cpp_next(Cpp *cpp, Token *out);

/* Fully expands a token array in isolation (a macro argument). */
static void cpp_expand_tokens(Cpp *cpp, Token *in, size_t n, Vec *out)
{
    Vec saved = cpp->stack;
    vec_init(&cpp->stack, cpp->arena, sizeof(InputSrc));
    cpp_push_tokens(cpp, in, n);
    Token t;
    while (cpp_next(cpp, &t))
        vec_push_val(out, Token, t);
    cpp->stack = saved;
}

/* Finishes one macro argument: whitespace before its first token and line
   breaks inside it are dropped, so an expansion prints on one line. */
static void cpp_finish_arg(Vec *args, Vec *cur)
{
    Token *toks = vec_data(cur, Token);
    size_t n = vec_len(cur);
    for (size_t i = 0; i < n; i++)
        toks[i].flags &= (uint16_t)~TF_BOL;
    if (n > 0)
        toks[0].flags &= (uint16_t)~TF_SPACE;
    Arg *a = (Arg *)vec_push(args);
    a->raw = toks;
    a->raw_n = n;
    a->exp = NULL;
    a->exp_n = 0;
}

/* Collects the arguments of a function-like macro invocation. The '(' has
   already been seen. */
static bool cpp_collect_args(Cpp *cpp, Macro *m, Token *name_tok, Vec *args,
                             HideSet **hs_rparen)
{
    Token t;
    cpp_raw_token(cpp, &t); /* the '(' */
    size_t nparams = vec_len(&m->params);
    Vec cur;
    vec_init(&cur, cpp->arena, sizeof(Token));
    int depth = 0;
    bool closed = false;
    HideSet *rparen_hs = NULL;

    while (cpp_raw_token(cpp, &t)) {
        if (t.kind == TK_COMMENT)
            continue;
        if (t.kind == TK_PUNCT) {
            if (t.id == P_LPAREN) {
                depth++;
            } else if (t.id == P_RPAREN) {
                if (depth == 0) {
                    closed = true;
                    rparen_hs = t.hs;
                    break;
                }
                depth--;
            } else if (t.id == P_COMMA && depth == 0) {
                bool variadic_tail = m->is_variadic && vec_len(args) >= nparams - 1;
                if (!variadic_tail) {
                    cpp_finish_arg(args, &cur);
                    vec_init(&cur, cpp->arena, sizeof(Token));
                    continue;
                }
            }
        }
        vec_push_val(&cur, Token, t);
    }
    if (!closed) {
        diag_report(cpp->diag, ERR_CPP_UNTERMINATED_ARGS, name_tok->exp_loc);
        return false;
    }
    *hs_rparen = rparen_hs;

    if (nparams > 0) {
        cpp_finish_arg(args, &cur);
    } else if (vec_len(&cur) > 0) {
        diag_report(cpp->diag, ERR_CPP_TOO_MANY_ARGS, name_tok->exp_loc);
        return false;
    }

    size_t given = vec_len(args);
    if (m->is_variadic) {
        while (given < nparams) {
            Arg *a = (Arg *)vec_push(args);
            a->raw = NULL;
            a->raw_n = 0;
            given++;
        }
    } else if (given < nparams) {
        diag_report(cpp->diag, ERR_CPP_TOO_FEW_ARGS, name_tok->exp_loc);
        return false;
    } else if (given > nparams) {
        diag_report(cpp->diag, ERR_CPP_TOO_MANY_ARGS, name_tok->exp_loc);
        return false;
    }
    return true;
}

static void cpp_expand_builtin(Cpp *cpp, Macro *m, Token *name_tok)
{
    const char *file;
    unsigned line, col;
    src_locate(cpp->src, name_tok->exp_loc, &file, &line, &col);
    if (!file)
        file = "<unknown>";

    Token t = *name_tok;
    t.id = 0;
    t.flags |= TF_MACRO;
    t.hs = hs_add(cpp->arena, name_tok->hs, m->name);
    char *text;
    if (m->builtin == MB_FILE) {
        StrBuf sb;
        sb_init(&sb, cpp->arena);
        sb_putc(&sb, '"');
        for (const char *p = file; *p; p++) {
            if (*p == '"' || *p == '\\')
                sb_putc(&sb, '\\');
            sb_putc(&sb, *p);
        }
        sb_putc(&sb, '"');
        text = sb_take(&sb);
        t.kind = TK_STRING;
    } else {
        text = arena_printf(cpp->arena, "%u", line);
        t.kind = TK_NUMBER;
    }
    t.text = intern(cpp->intern, text, strlen(text));
    t.len = (uint32_t)strlen(text);
    Token *arr = (Token *)arena_alloc(cpp->arena, sizeof(Token), 8);
    *arr = t;
    cpp_push_tokens(cpp, arr, 1);
}

static bool cpp_try_expand(Cpp *cpp, Macro *m, Token *name_tok)
{
    if (cpp->budget <= 0) {
        diag_report(cpp->diag, ERR_CPP_RECURSION, name_tok->exp_loc, cpp->budget_limit);
        cpp->diag->fatal = true;
        return false;
    }
    if (m->builtin != MB_NONE) {
        cpp_expand_builtin(cpp, m, name_tok);
        return true;
    }
    if (!m->is_func) {
        HideSet *hs = hs_add(cpp->arena, name_tok->hs, m->name);
        size_t n = 0;
        Token *toks = cpp_subst(cpp, m, name_tok, NULL, hs, &n);
        cpp->budget -= (long)n;
        cpp_push_tokens(cpp, toks, n);
        return true;
    }

    Token t;
    if (!cpp_peek_raw(cpp, &t))
        return false;
    if (!token_is(&t, P_LPAREN))
        return false;

    Vec args;
    vec_init(&args, cpp->arena, sizeof(Arg));
    HideSet *hs_rparen = NULL;
    if (!cpp_collect_args(cpp, m, name_tok, &args, &hs_rparen))
        return true;

    HideSet *hs = hs_intersect(cpp->arena, name_tok->hs, hs_rparen);
    hs = hs_add(cpp->arena, hs, m->name);

    for (size_t i = 0; i < vec_len(&args); i++) {
        Arg *a = &vec_get(&args, Arg, i);
        Vec exp;
        vec_init(&exp, cpp->arena, sizeof(Token));
        cpp_expand_tokens(cpp, a->raw, a->raw_n, &exp);
        a->exp = vec_data(&exp, Token);
        a->exp_n = vec_len(&exp);
    }

    size_t n = 0;
    Token *toks = cpp_subst(cpp, m, name_tok, &args, hs, &n);
    cpp->budget -= (long)n;
    cpp_push_tokens(cpp, toks, n);
    return true;
}

/* Next token, with directives processed. */
static bool cpp_raw(Cpp *cpp, Token *out);

static void cpp_directive(Cpp *cpp, Token *hash);

static bool cpp_raw(Cpp *cpp, Token *out)
{
    for (;;) {
        if (!cpp_raw_token(cpp, out))
            return false;
        if (out->kind == TK_PUNCT && out->id == P_HASH && (out->flags & TF_BOL)) {
            InputSrc *s = cpp_top(cpp);
            if (s && s->kind == IS_FILE) {
                cpp_directive(cpp, out);
                continue;
            }
        }
        return true;
    }
}

/* _Pragma("...") is accepted and ignored: the only pragma ncc honours,
   #pragma once, cannot be expressed through it. */
static bool cpp_skip_pragma_operator(Cpp *cpp)
{
    Token t;
    if (!cpp_peek_raw(cpp, &t) || !token_is(&t, P_LPAREN))
        return false;
    cpp_raw_token(cpp, &t); /* '(' */
    if (!cpp_raw_token(cpp, &t) || t.kind != TK_STRING)
        return false;
    if (!cpp_raw_token(cpp, &t) || !token_is(&t, P_RPAREN))
        return false;
    return true;
}

static bool cpp_next(Cpp *cpp, Token *out)
{
    for (;;) {
        if (vec_len(&cpp->pending_comments) > 0) {
            *out = vec_get(&cpp->pending_comments, Token, 0);
            for (size_t i = 1; i < vec_len(&cpp->pending_comments); i++)
                vec_get(&cpp->pending_comments, Token, i - 1) =
                    vec_get(&cpp->pending_comments, Token, i);
            cpp->pending_comments.len--;
            return true;
        }
        if (!cpp_raw(cpp, out))
            return false;
        if (out->kind != TK_IDENT || (out->flags & TF_NOEXPAND))
            return true;
        if (hs_contains(out->hs, out->text))
            return true;
        if (strcmp(out->text, "_Pragma") == 0 && cpp_skip_pragma_operator(cpp))
            continue;
        Macro *m = (Macro *)map_get(&cpp->macros, out->text);
        if (m && cpp_try_expand(cpp, m, out))
            continue;
        return true;
    }
}

/* ---- directives ---- */

static bool cpp_eval_line(Cpp *cpp, Vec *line, SrcLoc loc, bool *result);

static bool cpp_push_include(Cpp *cpp, const char *name, bool is_angle, SrcLoc from,
                             bool as_path);

static void cpp_do_define(Cpp *cpp, Token *hash)
{
    Token name;
    if (!cpp_raw_token(cpp, &name) || name.kind != TK_IDENT || (name.flags & TF_BOL)) {
        diag_report(cpp->diag, ERR_CPP_MACRO_NAME,
                    name.kind == TK_EOF ? hash->loc : name.loc);
        if (name.kind != TK_EOF && !(name.flags & TF_BOL))
            cpp_skip_rest_of_line(cpp);
        return;
    }
    bool is_func = false, variadic = false;
    Vec params;
    vec_init(&params, cpp->arena, sizeof(const char *));
    Token t;
    bool have = cpp_raw_token(cpp, &t);
    if (have && token_is(&t, P_LPAREN) && !(t.flags & TF_SPACE)) {
        is_func = true;
        for (;;) {
            if (!cpp_raw_token(cpp, &t) || (t.flags & TF_BOL)) {
                diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, t.loc);
                return;
            }
            if (token_is(&t, P_RPAREN))
                break;
            if (token_is(&t, P_ELLIPSIS)) {
                variadic = true;
                vec_push_val(&params, const char *,
                             intern_cstr(cpp->intern, "__VA_ARGS__"));
                if (!cpp_raw_token(cpp, &t) || !token_is(&t, P_RPAREN)) {
                    diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, t.loc);
                    cpp_skip_rest_of_line(cpp);
                    return;
                }
                break;
            }
            if (t.kind != TK_IDENT) {
                diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, t.loc);
                cpp_skip_rest_of_line(cpp);
                return;
            }
            for (size_t k = 0; k < vec_len(&params); k++)
                if (vec_get(&params, const char *, k) == t.text) {
                    diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, t.loc);
                    cpp_skip_rest_of_line(cpp);
                    return;
                }
            vec_push_val(&params, const char *, t.text);
            if (!cpp_raw_token(cpp, &t) || (t.flags & TF_BOL)) {
                diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, t.loc);
                return;
            }
            if (token_is(&t, P_COMMA))
                continue;
            if (token_is(&t, P_RPAREN))
                break;
            diag_report(cpp->diag, ERR_CPP_MACRO_PARAMS, t.loc);
            cpp_skip_rest_of_line(cpp);
            return;
        }
        have = cpp_raw_token(cpp, &t);
    }

    Vec body;
    vec_init(&body, cpp->arena, sizeof(Token));
    while (have && !(t.flags & TF_BOL)) {
        if (t.kind != TK_COMMENT)
            vec_push_val(&body, Token, t);
        have = cpp_raw_token(cpp, &t);
    }
    if (have)
        cpp_unread(cpp, t);

    Token *b = vec_data(&body, Token);
    size_t bn = vec_len(&body);
    if (bn > 0)
        b[0].flags &= (uint16_t)~(TF_SPACE | TF_BOL);
    if (bn > 0 && token_is(&b[0], P_HASHHASH)) {
        diag_report(cpp->diag, ERR_CPP_HASHHASH, b[0].loc);
    } else if (bn > 0 && token_is(&b[bn - 1], P_HASHHASH)) {
        diag_report(cpp->diag, ERR_CPP_HASHHASH, b[bn - 1].loc);
    }
    if (is_func) {
        for (size_t i = 0; i < bn; i++)
            if (token_is(&b[i], P_HASH) &&
                (i + 1 >= bn || cpp_find_param(&params, &b[i + 1]) < 0))
                diag_report(cpp->diag, ERR_CPP_HASH, b[i].loc);
    }
    cpp_define_macro(cpp, name.text, b, bn, is_func, &params, variadic, name.loc);
}

static void cpp_do_undef(Cpp *cpp, Token *hash)
{
    Token t;
    if (!cpp_raw_token(cpp, &t) || t.kind != TK_IDENT || (t.flags & TF_BOL)) {
        diag_report(cpp->diag, ERR_CPP_MACRO_NAME,
                    t.kind == TK_EOF ? hash->loc : t.loc);
        return;
    }
    map_put(&cpp->macros, t.text, NULL);
    cpp_skip_rest_of_line(cpp);
}

static void cpp_do_include(Cpp *cpp, Token *hash)
{
    InputSrc *s = cpp_top(cpp);
    Token t;
    const char *name = NULL;
    bool is_angle = false;
    bool have = false;

    if (s && s->kind == IS_FILE && !s->has_pushback) {
        if (lex_next_header_name(&s->lex, &t)) {
            have = true;
            is_angle = t.text[0] == '<';
            size_t len = t.len >= 2 ? t.len - 2 : 0;
            name = arena_strndup(cpp->arena, t.text + 1, len);
        }
    }
    if (!have) {
        Vec line;
        vec_init(&line, cpp->arena, sizeof(Token));
        cpp_read_line(cpp, &line);
        Vec exp;
        vec_init(&exp, cpp->arena, sizeof(Token));
        cpp_expand_tokens(cpp, vec_data(&line, Token), vec_len(&line), &exp);
        if (vec_len(&exp) == 0) {
            diag_report(cpp->diag, ERR_CPP_INCLUDE, hash->loc, "<missing>");
            return;
        }
        Token *first = &vec_get(&exp, Token, 0);
        StrBuf sb;
        sb_init(&sb, cpp->arena);
        if (token_is(first, P_LT)) {
            size_t i = 1;
            for (; i < vec_len(&exp); i++) {
                Token *x = &vec_get(&exp, Token, i);
                if (token_is(x, P_GT))
                    break;
                sb_write(&sb, x->text, x->len);
            }
            if (i == vec_len(&exp)) {
                diag_report(cpp->diag, ERR_CPP_INCLUDE, hash->loc, "<missing>");
                return;
            }
            is_angle = true;
        } else if (first->kind == TK_STRING && first->len >= 2) {
            sb_write(&sb, first->text + 1, first->len - 2);
        } else {
            diag_report(cpp->diag, ERR_CPP_INCLUDE, hash->loc,
                        token_desc(first, cpp->arena));
            return;
        }
        name = sb_take(&sb);
    }
    cpp_push_include(cpp, name, is_angle, hash->loc, false);
}

static size_t cpp_file_depth(Cpp *cpp)
{
    size_t d = 0;
    for (size_t i = 0; i < vec_len(&cpp->stack); i++)
        if (vec_get(&cpp->stack, InputSrc, i).kind == IS_FILE)
            d++;
    return d;
}

static bool cpp_push_include(Cpp *cpp, const char *name, bool is_angle, SrcLoc from,
                             bool as_path)
{
    if (!name || name[0] == '\0') {
        diag_report(cpp->diag, ERR_CPP_INCLUDE, from, name ? name : "<missing>");
        return false;
    }
    const char *found = NULL;
    if (as_path && plat_file_exists(name))
        found = arena_strdup(cpp->arena, name);

    if (!found && !is_angle) {
        InputSrc *s = cpp_top(cpp);
        if (s && s->kind == IS_FILE) {
            SrcFile *f = s->lex.file;
            const char *dir = src_path_dir(cpp->arena, f->path ? f->path : f->display);
            const char *cand = arena_printf(cpp->arena, "%s%s", dir, name);
            if (plat_file_exists(cand))
                found = cand;
        }
        for (size_t i = 0; !found && i < vec_len(&cpp->include_dirs); i++) {
            IncludeDir *d = &vec_get(&cpp->include_dirs, IncludeDir, i);
            if (d->kind != INC_QUOTE)
                continue;
            const char *cand = arena_printf(cpp->arena, "%s/%s", d->path, name);
            if (plat_file_exists(cand))
                found = cand;
        }
    }
    for (size_t i = 0; !found && i < vec_len(&cpp->include_dirs); i++) {
        IncludeDir *d = &vec_get(&cpp->include_dirs, IncludeDir, i);
        if (d->kind != INC_ANGLE)
            continue;
        const char *cand = arena_printf(cpp->arena, "%s/%s", d->path, name);
        if (plat_file_exists(cand))
            found = cand;
    }
    if (!found && cpp->sys_include_dir) {
        const char *cand = arena_printf(cpp->arena, "%s/%s", cpp->sys_include_dir, name);
        if (plat_file_exists(cand))
            found = cand;
    }
    if (!found) {
        diag_report(cpp->diag, ERR_CPP_INCLUDE, from, name);
        return false;
    }
    if (cpp_file_depth(cpp) >= CPP_MAX_INCLUDE_DEPTH) {
        diag_report(cpp->diag, ERR_CPP_INCLUDE_DEPTH, from);
        return false;
    }
    if (map_get_str(&cpp->pragma_once, found, strlen(found)))
        return true;
    uint32_t id = 0;
    if (!src_add_file(cpp->src, found, found, &id, cpp->diag))
        return false;
    vec_push_val(&cpp->open_files, const char *, arena_strdup(cpp->arena, found));
    cpp_push_file(cpp, id);
    return true;
}

static void cpp_skip_group(Cpp *cpp);

static void cpp_do_if(Cpp *cpp, Token *hash, int kind)
{
    bool parent_active = vec_len(&cpp->conds) == 0 ||
                         vec_last(&cpp->conds, Cond).active;
    bool v = false;
    if (parent_active) {
        if (kind == 0) {
            Vec line;
            vec_init(&line, cpp->arena, sizeof(Token));
            cpp_read_line(cpp, &line);
            if (vec_len(&line) == 0)
                diag_report(cpp->diag, ERR_CPP_EXPR, hash->loc);
            else
                cpp_eval_line(cpp, &line, hash->loc, &v);
        } else {
            Token t;
            if (!cpp_raw_token(cpp, &t) || t.kind != TK_IDENT || (t.flags & TF_BOL)) {
                diag_report(cpp->diag, ERR_CPP_MACRO_NAME,
                            t.kind == TK_EOF ? hash->loc : t.loc);
            } else {
                bool def = map_get(&cpp->macros, t.text) != NULL;
                v = kind == 1 ? def : !def;
            }
            cpp_skip_rest_of_line(cpp);
        }
    } else {
        cpp_skip_rest_of_line(cpp);
    }
    Cond *c = (Cond *)vec_push(&cpp->conds);
    c->active = parent_active && v;
    c->was_taken = c->active;
    c->in_else = false;
    c->parent_active = parent_active;
    c->loc = hash->loc;
    if (!c->active)
        cpp_skip_group(cpp);
}

static void cpp_do_elif(Cpp *cpp, Token *hash, const char *which)
{
    if (vec_len(&cpp->conds) == 0) {
        diag_report(cpp->diag, ERR_CPP_UNEXPECTED_COND, hash->loc, which);
        cpp_skip_rest_of_line(cpp);
        return;
    }
    Cond *c = &vec_last(&cpp->conds, Cond);
    if (c->in_else)
        diag_report(cpp->diag, ERR_CPP_ELSE_AFTER_ELSE, hash->loc);
    c->active = false;
    cpp_skip_rest_of_line(cpp);
    cpp_skip_group(cpp);
}

static void cpp_do_else(Cpp *cpp, Token *hash)
{
    if (vec_len(&cpp->conds) == 0) {
        diag_report(cpp->diag, ERR_CPP_UNEXPECTED_COND, hash->loc, "else");
        cpp_skip_rest_of_line(cpp);
        return;
    }
    Cond *c = &vec_last(&cpp->conds, Cond);
    if (c->in_else)
        diag_report(cpp->diag, ERR_CPP_ELSE_AFTER_ELSE, hash->loc);
    c->in_else = true;
    c->active = false;
    cpp_skip_rest_of_line(cpp);
    cpp_skip_group(cpp);
}

static void cpp_do_endif(Cpp *cpp, Token *hash)
{
    if (vec_len(&cpp->conds) == 0)
        diag_report(cpp->diag, ERR_CPP_UNEXPECTED_ENDIF, hash->loc);
    else
        cpp->conds.len--;
    cpp_skip_rest_of_line(cpp);
}

/* Consumes an inactive group up to and including the next #elif, #else or
   #endif that belongs to the current conditional. */
static void cpp_skip_group(Cpp *cpp)
{
    int depth = 0;
    for (;;) {
        Token t;
        if (!cpp_raw_token(cpp, &t)) {
            for (size_t i = 0; i < vec_len(&cpp->conds); i++)
                diag_report(cpp->diag, ERR_CPP_UNTERMINATED, vec_get(&cpp->conds, Cond, i).loc);
            cpp->conds.len = 0;
            return;
        }
        if (!(t.kind == TK_PUNCT && t.id == P_HASH && (t.flags & TF_BOL)))
            continue;
        Token name;
        if (!cpp_raw_token(cpp, &name))
            continue;
        if (name.kind != TK_IDENT || (name.flags & TF_BOL))
            continue;
        const char *d = name.text;
        if (strcmp(d, "if") == 0 || strcmp(d, "ifdef") == 0 || strcmp(d, "ifndef") == 0) {
            depth++;
            continue;
        }
        if (strcmp(d, "endif") == 0) {
            if (depth == 0) {
                if (vec_len(&cpp->conds) > 0)
                    cpp->conds.len--;
                cpp_skip_rest_of_line(cpp);
                return;
            }
            depth--;
            continue;
        }
        if ((strcmp(d, "elif") == 0 || strcmp(d, "else") == 0) && depth == 0) {
            Cond *c = vec_len(&cpp->conds) > 0 ? &vec_last(&cpp->conds, Cond) : NULL;
            if (!c) {
                cpp_skip_rest_of_line(cpp);
                continue;
            }
            bool is_else = strcmp(d, "else") == 0;
            if (c->in_else)
                diag_report(cpp->diag, ERR_CPP_ELSE_AFTER_ELSE, name.loc);
            if (is_else) {
                c->in_else = true;
                if (!c->was_taken && c->parent_active) {
                    c->active = true;
                    c->was_taken = true;
                    cpp_skip_rest_of_line(cpp);
                    return;
                }
                cpp_skip_rest_of_line(cpp);
                continue;
            }
            Vec line;
            vec_init(&line, cpp->arena, sizeof(Token));
            cpp_read_line(cpp, &line);
            if (!c->was_taken && c->parent_active) {
                bool v = false;
                if (vec_len(&line) == 0)
                    diag_report(cpp->diag, ERR_CPP_EXPR, name.loc);
                else
                    cpp_eval_line(cpp, &line, name.loc, &v);
                if (v) {
                    c->active = true;
                    c->was_taken = true;
                    return;
                }
            }
            continue;
        }
        /* any other directive inside a skipped group is ignored */
        cpp_skip_rest_of_line(cpp);
    }
}

static void cpp_do_line(Cpp *cpp, Token *hash)
{
    Vec line;
    vec_init(&line, cpp->arena, sizeof(Token));
    cpp_read_line(cpp, &line);
    Vec exp;
    vec_init(&exp, cpp->arena, sizeof(Token));
    cpp_expand_tokens(cpp, vec_data(&line, Token), vec_len(&line), &exp);
    if (vec_len(&exp) == 0 || vec_get(&exp, Token, 0).kind != TK_NUMBER) {
        diag_report(cpp->diag, ERR_CPP_LINE, hash->loc);
        return;
    }
    Token *num = &vec_get(&exp, Token, 0);
    for (uint32_t i = 0; i < num->len; i++)
        if (num->text[i] < '0' || num->text[i] > '9') {
            diag_report(cpp->diag, ERR_CPP_LINE, num->loc);
            return;
        }
    unsigned long ln = strtoul(num->text, NULL, 10);
    const char *file = NULL;
    if (vec_len(&exp) >= 2) {
        Token *st = &vec_get(&exp, Token, 1);
        if (st->kind != TK_STRING || st->len < 2) {
            diag_report(cpp->diag, ERR_CPP_LINE, st->loc);
            return;
        }
        file = arena_strndup(cpp->arena, st->text + 1, st->len - 2);
    }
    InputSrc *s = cpp_top(cpp);
    if (!s || s->kind != IS_FILE)
        return;
    SrcFile *f = s->lex.file;
    uint32_t raw = s->has_pushback ? src_raw_offset(f, s->pushback.loc.off)
                                   : src_raw_offset(f, s->lex.pos);
    src_add_line_remap(f, cpp->arena, raw, (uint32_t)ln,
                       file ? intern_cstr(cpp->intern, file) : f->display);
}

static void cpp_do_message(Cpp *cpp, Token *hash, bool is_error)
{
    Vec line;
    vec_init(&line, cpp->arena, sizeof(Token));
    cpp_read_line(cpp, &line);
    StrBuf sb;
    sb_init(&sb, cpp->arena);
    for (size_t i = 0; i < vec_len(&line); i++) {
        Token *t = &vec_get(&line, Token, i);
        if (i > 0 && (t->flags & TF_SPACE))
            sb_putc(&sb, ' ');
        sb_write(&sb, t->text, t->len);
    }
    diag_report(cpp->diag, is_error ? ERR_CPP_ERROR : WARN_CPP_WARNING, hash->loc,
                sb_str(&sb));
}

static void cpp_do_pragma(Cpp *cpp, Token *hash)
{
    Vec line;
    vec_init(&line, cpp->arena, sizeof(Token));
    cpp_read_line(cpp, &line);
    if (vec_len(&line) == 0)
        return;
    Token *first = &vec_get(&line, Token, 0);
    if (first->kind == TK_IDENT && strcmp(first->text, "once") == 0) {
        InputSrc *s = cpp_top(cpp);
        if (s && s->kind == IS_FILE) {
            SrcFile *f = s->lex.file;
            const char *path = f->path ? f->path : f->display;
            map_put_str(&cpp->pragma_once, path, strlen(path), (void *)path);
        }
    }
    (void)hash;
}

static void cpp_directive(Cpp *cpp, Token *hash)
{
    Token name;
    if (!cpp_raw_token(cpp, &name))
        return;
    if (name.kind == TK_COMMENT) {
        if (!cpp_raw_token(cpp, &name))
            return;
    }
    if (name.kind != TK_IDENT || (name.flags & TF_BOL)) {
        if (name.flags & TF_BOL) {
            cpp_unread(cpp, name); /* null directive */
            return;
        }
        diag_report(cpp->diag, ERR_CPP_DIRECTIVE, name.loc,
                    token_desc(&name, cpp->arena));
        cpp_skip_rest_of_line(cpp);
        return;
    }
    const char *d = name.text;
    if (strcmp(d, "define") == 0)
        cpp_do_define(cpp, hash);
    else if (strcmp(d, "undef") == 0)
        cpp_do_undef(cpp, hash);
    else if (strcmp(d, "include") == 0)
        cpp_do_include(cpp, hash);
    else if (strcmp(d, "if") == 0)
        cpp_do_if(cpp, hash, 0);
    else if (strcmp(d, "ifdef") == 0)
        cpp_do_if(cpp, hash, 1);
    else if (strcmp(d, "ifndef") == 0)
        cpp_do_if(cpp, hash, 2);
    else if (strcmp(d, "elif") == 0)
        cpp_do_elif(cpp, hash, "elif");
    else if (strcmp(d, "else") == 0)
        cpp_do_else(cpp, hash);
    else if (strcmp(d, "endif") == 0)
        cpp_do_endif(cpp, hash);
    else if (strcmp(d, "line") == 0)
        cpp_do_line(cpp, hash);
    else if (strcmp(d, "error") == 0)
        cpp_do_message(cpp, hash, true);
    else if (strcmp(d, "warning") == 0)
        cpp_do_message(cpp, hash, false);
    else if (strcmp(d, "pragma") == 0)
        cpp_do_pragma(cpp, hash);
    else {
        diag_report(cpp->diag, ERR_CPP_DIRECTIVE, name.loc, d);
        cpp_skip_rest_of_line(cpp);
    }
}

/* ---- #if evaluation ---- */

/* Replaces `defined X` and `defined(X)` by 0 or 1 before expansion. */
static void cpp_replace_defined(Cpp *cpp, Vec *line, Vec *out)
{
    size_t len = vec_len(line);
    for (size_t i = 0; i < len; i++) {
        Token *t = &vec_get(line, Token, i);
        if (t->kind != TK_IDENT || strcmp(t->text, "defined") != 0) {
            vec_push_val(out, Token, *t);
            continue;
        }
        size_t j = i + 1;
        bool paren = false;
        if (j < len && token_is(&vec_get(line, Token, j), P_LPAREN)) {
            paren = true;
            j++;
        }
        bool ok = j < len && vec_get(line, Token, j).kind == TK_IDENT;
        if (!ok) {
            diag_report(cpp->diag, ERR_CPP_EXPR, t->loc);
            Token z = *t;
            z.kind = TK_NUMBER;
            z.id = 0;
            z.text = intern_cstr(cpp->intern, "0");
            z.len = 1;
            vec_push_val(out, Token, z);
            continue;
        }
        bool def = map_get(&cpp->macros, vec_get(line, Token, j).text) != NULL;
        j++;
        if (paren) {
            if (j < len && token_is(&vec_get(line, Token, j), P_RPAREN)) {
                j++;
            } else {
                diag_report(cpp->diag, ERR_CPP_EXPR_PAREN, t->loc);
            }
        }
        Token z = *t;
        z.kind = TK_NUMBER;
        z.id = 0;
        z.text = intern_cstr(cpp->intern, def ? "1" : "0");
        z.len = 1;
        vec_push_val(out, Token, z);
        i = j - 1;
    }
}

static bool cpp_eval_line(Cpp *cpp, Vec *line, SrcLoc loc, bool *result)
{
    Vec defined;
    vec_init(&defined, cpp->arena, sizeof(Token));
    cpp_replace_defined(cpp, line, &defined);
    Vec exp;
    vec_init(&exp, cpp->arena, sizeof(Token));
    cpp_expand_tokens(cpp, vec_data(&defined, Token), vec_len(&defined), &exp);
    return cpp_eval_cond(cpp, vec_data(&exp, Token), vec_len(&exp), loc, result);
}

/* ---- driver ---- */

Token *cpp_run(Cpp *cpp, uint32_t file_id, size_t *count)
{
    Vec out;
    vec_init(&out, cpp->arena, sizeof(Token));
    size_t out_len = 0;
    cpp->out_len = &out_len;
    vec_clear(&cpp->events);
    cpp->stack.len = 0;
    cpp->conds.len = 0;
    cpp->pending_comments.len = 0;

    cpp->main_file_id = file_id;
    cpp_push_file(cpp, file_id);
    for (size_t i = vec_len(&cpp->pre_includes); i > 0; i--)
        cpp_push_include(cpp, vec_get(&cpp->pre_includes, const char *, i - 1), false,
                         SRC_LOC_NONE, true);

    Token t;
    for (;;) {
        /* The expansion budget is per run of macro expansion: it is reset
           only when no expansion is still pending on the input stack. */
        bool fresh = true;
        for (size_t i = 0; i < vec_len(&cpp->stack); i++)
            if (vec_get(&cpp->stack, InputSrc, i).kind == IS_TOKENS) {
                fresh = false;
                break;
            }
        if (fresh)
            cpp->budget = cpp->budget_limit;
        out_len = vec_len(&out);
        if (!cpp_next(cpp, &t))
            break;
        vec_push_val(&out, Token, t);
        if (cpp->diag->fatal)
            break;
    }
    for (size_t i = 0; i < vec_len(&cpp->conds); i++)
        diag_report(cpp->diag, ERR_CPP_UNTERMINATED, vec_get(&cpp->conds, Cond, i).loc);
    cpp->conds.len = 0;

    Token eof;
    memset(&eof, 0, sizeof eof);
    eof.kind = TK_EOF;
    eof.text = "";
    eof.loc = vec_len(&out) > 0 ? vec_last(&out, Token).loc : SRC_LOC_NONE;
    eof.exp_loc = eof.loc;
    vec_push_val(&out, Token, eof);

    cpp->out_len = NULL;
    *count = vec_len(&out);
    return vec_data(&out, Token);
}

static bool is_ident_cont_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_';
}

/* True when printing two tokens back to back would merge them. */
static bool cpp_needs_space(const Token *a, const Token *b)
{
    if (!a || a->len == 0 || b->len == 0)
        return false;
    char x = a->text[a->len - 1];
    char y = b->text[0];
    bool ax = is_ident_cont_char(x) || x == '.';
    bool by = is_ident_cont_char(y) || y == '.' || y == '"' || y == '\'';
    if (ax && by)
        return true;
    if (a->kind == TK_NUMBER && (y == '+' || y == '-') &&
        (x == 'e' || x == 'E' || x == 'p' || x == 'P'))
        return true;
    /* A number that came out of a macro could otherwise absorb a following
       sign into a single pp-number. */
    if (a->kind == TK_NUMBER && (y == '+' || y == '-') &&
        (a->flags & (TF_MACRO | TF_PASTED)))
        return true;
    if (a->kind == TK_PUNCT && b->kind == TK_PUNCT) {
        static const char *const pairs[] = {
            "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||",
            "*=", "/=", "%=", "+=", "-=", "&=", "^=", "|=", "##", "<:", ":>",
            "<%", "%>", "%:", "//", "/*", "..", NULL
        };
        char buf[3];
        buf[0] = x;
        buf[1] = y;
        buf[2] = '\0';
        for (size_t i = 0; pairs[i]; i++)
            if (strncmp(pairs[i], buf, 2) == 0)
                return true;
    }
    return false;
}

void cpp_write(const Cpp *cpp, FILE *out, const Token *toks, size_t n,
               const CppWriteOptions *o)
{
    const char *cur_file = NULL;
    unsigned cur_line = 0;
    bool at_line_start = true;
    bool first = true;
    const Token *prev = NULL;
    size_t ev = 0;

    if (o->line_markers) {
        SrcFile *mf = src_file(cpp->src, cpp->main_file_id);
        const char *mname = mf ? mf->display : "<unknown>";
        fprintf(out, "# 1 \"%s\"\n", mname);
        cur_file = mname;
        cur_line = 1;
        at_line_start = true;
        first = false;
    }

    for (size_t i = 0; i < n; i++) {
        const Token *t = &toks[i];
        if (t->kind == TK_EOF)
            break;
        if (t->kind == TK_COMMENT && !o->comments)
            continue;

        SrcLoc loc = (t->flags & TF_MACRO) ? t->exp_loc : t->loc;
        const char *file;
        unsigned line, col;
        src_locate(cpp->src, loc, &file, &line, &col);
        if (!file)
            file = "<unknown>";

        if (o->line_markers) {
            bool emitted = false;
            while (ev < vec_len(&cpp->events) &&
                   vec_get(&cpp->events, MarkerEvent, ev).index <= i) {
                MarkerEvent *e = &vec_get(&cpp->events, MarkerEvent, ev);
                ev++;
                if (!at_line_start)
                    fputc('\n', out);
                if (e->entering) {
                    SrcFile *ef = src_file(cpp->src, e->file_id);
                    const char *ename = ef ? ef->display : "<unknown>";
                    fprintf(out, "# 1 \"%s\" 1\n", ename);
                    cur_file = ename;
                    cur_line = 1;
                } else {
                    fprintf(out, "# %u \"%s\" 2\n", line, file);
                    cur_file = file;
                    cur_line = line;
                }
                at_line_start = true;
                emitted = true;
            }
            if (!emitted) {
                bool need = first || file != cur_file || line < cur_line || line > cur_line + 8;
                if (need) {
                    if (!at_line_start)
                        fputc('\n', out);
                    fprintf(out, "# %u \"%s\"\n", first ? 1u : line, file);
                    cur_file = file;
                    cur_line = first ? 1u : line;
                    at_line_start = true;
                }
            }
            while (cur_line < line) {
                fputc('\n', out);
                cur_line++;
                at_line_start = true;
            }
        } else if ((t->flags & TF_BOL) && !at_line_start) {
            fputc('\n', out);
            at_line_start = true;
        }

        if ((t->flags & TF_SPACE) || (!at_line_start && cpp_needs_space(prev, t)))
            fputc(' ', out);
        fwrite(t->text, 1, t->len, out);
        at_line_start = false;
        prev = t;
        first = false;
    }
    if (!at_line_start)
        fputc('\n', out);
}

void cpp_dump_macros(const Cpp *cpp, FILE *out)
{
    for (size_t i = 0; i < vec_len(&cpp->macro_order); i++) {
        Macro *m = vec_get(&cpp->macro_order, Macro *, i);
        Macro *cur = (Macro *)map_get(&cpp->macros, m->name);
        if (!cur || cur->builtin != MB_NONE)
            continue;
        fprintf(out, "#define %s", cur->name);
        if (cur->is_func) {
            fputc('(', out);
            for (size_t k = 0; k < vec_len(&cur->params); k++) {
                if (k)
                    fputc(',', out);
                const char *p = vec_get(&cur->params, const char *, k);
                if (cur->is_variadic && strcmp(p, "__VA_ARGS__") == 0)
                    fputs("...", out);
                else
                    fputs(p, out);
            }
            fputc(')', out);
        }
        for (size_t k = 0; k < cur->body_len; k++) {
            const Token *t = &cur->body[k];
            fputc(' ', out);
            fwrite(t->text, 1, t->len, out);
        }
        fputc('\n', out);
    }
}

const Vec *cpp_included_files(const Cpp *cpp)
{
    return &cpp->open_files;
}
