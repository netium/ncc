/* Helpers shared by the compiler's unit and component tests. */
#ifndef NCC_TESTLIB_TESTUTIL_H
#define NCC_TESTLIB_TESTUTIL_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast/ast_print.h"
#include "codegen/cg.h"
#include "cpp/cpp.h"
#include "ctx.h"
#include "ir/ir.h"
#include "lex/lexer.h"
#include "parse/parser.h"
#include "parse/scope.h"
#include "sema/sema.h"
#include "util/arena.h"
#include "util/vec.h"

typedef struct Lexed {
    Token *toks;
    size_t n;
} Lexed;

/* Lexes text into pp-tokens (no TK_EOF at the end). */
static inline void lex_text(CompilerContext *ctx, Lexed *out, const char *text)
{
    uint32_t id = src_add_buffer(&ctx->src, "t.c", text, strlen(text));
    SrcFile *f = src_file(&ctx->src, id);
    src_prepare(f, ctx->arena, true);
    Lexer lx;
    lex_init(&lx, f, ctx->arena, &ctx->intern, &ctx->diag);
    Vec v;
    vec_init(&v, ctx->arena, sizeof(Token));
    Token t;
    while (lex_next(&lx, &t))
        vec_push_val(&v, Token, t);
    out->toks = vec_data(&v, Token);
    out->n = vec_len(&v);
}

/* Lexes and converts (phases 5-7). The result ends with TK_EOF. */
static inline void lex_converted(CompilerContext *ctx, Lexed *out, const char *text)
{
    Lexed pp;
    lex_text(ctx, &pp, text);
    out->toks = lex_convert(ctx->arena, &ctx->diag, pp.toks, pp.n, &out->n);
}

static inline bool tok_text(const Token *t, const char *s)
{
    return t->len == strlen(s) && memcmp(t->text, s, t->len) == 0;
}

/* Joins token spellings with single spaces, for compact comparisons. */
static inline char *tokens_text(Arena *arena, const Token *toks, size_t n)
{
    size_t total = 1;
    for (size_t i = 0; i < n; i++)
        total += toks[i].len + 1;
    char *buf = (char *)arena_alloc(arena, total, 1);
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (toks[i].kind == TK_EOF)
            break;
        if (k)
            buf[k++] = ' ';
        memcpy(buf + k, toks[i].text, toks[i].len);
        k += toks[i].len;
    }
    buf[k] = '\0';
    return buf;
}

/* Preprocesses text and returns the tokens. defines and include_dirs are
   NULL-terminated arrays, or NULL. */
static inline Token *pp_tokens_setup(CompilerContext *ctx, const char *text, size_t *n,
                                     const char *const *defines,
                                     const char *const *include_dirs)
{
    uint32_t id = src_add_buffer(&ctx->src, "t.c", text, strlen(text));
    CppOptions co;
    memset(&co, 0, sizeof co);
    co.trigraphs = true;
    vec_init(&co.defines, ctx->arena, sizeof(const char *));
    vec_init(&co.undefs, ctx->arena, sizeof(const char *));
    vec_init(&co.pre_includes, ctx->arena, sizeof(const char *));
    vec_init(&co.include_dirs, ctx->arena, sizeof(IncludeDir));
    if (include_dirs)
        for (size_t i = 0; include_dirs[i]; i++) {
            IncludeDir d;
            d.path = include_dirs[i];
            d.kind = INC_ANGLE;
            vec_push_val(&co.include_dirs, IncludeDir, d);
        }
    Cpp *cpp = cpp_create(ctx, &co);
    cpp_add_predefined(cpp);
    if (defines)
        for (size_t i = 0; defines[i]; i++)
            cpp_add_define(cpp, defines[i]);
    return cpp_run(cpp, id, n);
}

/* Preprocesses a file on disk, so that "..." includes resolve relative to it. */
static inline Token *pp_file_setup(CompilerContext *ctx, const char *path, size_t *n,
                                   const char *const *defines,
                                   const char *const *include_dirs)
{
    uint32_t id = 0;
    if (!src_add_file(&ctx->src, path, path, &id, &ctx->diag))
        return NULL;
    CppOptions co;
    memset(&co, 0, sizeof co);
    co.trigraphs = true;
    vec_init(&co.defines, ctx->arena, sizeof(const char *));
    vec_init(&co.undefs, ctx->arena, sizeof(const char *));
    vec_init(&co.pre_includes, ctx->arena, sizeof(const char *));
    vec_init(&co.include_dirs, ctx->arena, sizeof(IncludeDir));
    if (include_dirs)
        for (size_t i = 0; include_dirs[i]; i++) {
            IncludeDir d;
            d.path = include_dirs[i];
            d.kind = INC_ANGLE;
            vec_push_val(&co.include_dirs, IncludeDir, d);
        }
    Cpp *cpp = cpp_create(ctx, &co);
    cpp_add_predefined(cpp);
    if (defines)
        for (size_t i = 0; defines[i]; i++)
            cpp_add_define(cpp, defines[i]);
    return cpp_run(cpp, id, n);
}

static inline Token *pp_tokens(CompilerContext *ctx, const char *text, size_t *n,
                               const char *const *defines)
{
    return pp_tokens_setup(ctx, text, n, defines, NULL);
}

/* Preprocesses text and returns the token spellings joined by spaces. */
static inline char *pp_text_setup(CompilerContext *ctx, const char *text,
                                  const char *const *defines,
                                  const char *const *include_dirs)
{
    size_t n = 0;
    Token *toks = pp_tokens_setup(ctx, text, &n, defines, include_dirs);
    return tokens_text(ctx->arena, toks, n);
}

static inline char *pp_text(CompilerContext *ctx, const char *text,
                            const char *const *defines)
{
    return pp_text_setup(ctx, text, defines, NULL);
}

/* ---- full front end: preprocess, convert, parse, check ---- */

typedef struct FrontEnd {
    CompilerContext *ctx;
    TranslationUnit *tu;
    Sema            *sema;
} FrontEnd;

static inline FrontEnd *front_end_new(void)
{
    FrontEnd *fe = (FrontEnd *)calloc(1, sizeof *fe);
    fe->ctx = ctx_create(NULL);
    return fe;
}

static inline void front_end_free(FrontEnd *fe)
{
    ctx_destroy(fe->ctx);
    free(fe);
}

/* Returns true when the source has no errors. */
static inline bool front_end_run(FrontEnd *fe, const char *text)
{
    CompilerContext *ctx = fe->ctx;
    /* Each run starts with a clean diagnostic state. */
    ctx->diag.n_errors = 0;
    ctx->diag.n_warnings = 0;
    ctx->diag.fatal = false;
    ctx->diag.entries.len = 0;
    size_t n = 0;
    Token *pp = pp_tokens(ctx, text, &n, NULL);
    size_t nt = 0;
    Token *toks = lex_convert(ctx->arena, &ctx->diag, pp, n, &nt);
    Parser *p = parser_create(ctx, toks, nt);
    fe->tu = parse_translation_unit(p);
    fe->sema = sema_create(ctx, fe->tu);
    return sema_check(fe->sema);
}

static inline char *front_end_dump(FrontEnd *fe)
{
    StrBuf sb;
    sb_init(&sb, fe->ctx->arena);
    ast_print(&sb, fe->tu, fe->ctx->arena);
    return sb_take(&sb);
}

/* Looks up a file-scope declaration by name. */
static inline Decl *front_end_decl(FrontEnd *fe, const char *name)
{
    Scope *fs = fe->tu->file_scope;
    for (size_t i = 0; i < vec_len(&fs->decls); i++) {
        Decl *d = vec_get(&fs->decls, Decl *, i);
        if (d->name && strcmp(d->name, name) == 0)
            return d;
    }
    return NULL;
}

/* ---- IR and code generation ---- */

/* Runs the front end and builds the IR module. Returns NULL and reports a
   failure when the source is rejected. */
static inline IrModule *front_end_ir(FrontEnd *fe, const char *src)
{
    if (!front_end_run(fe, src)) {
        test_fail(__FILE__, __LINE__, "front end rejected: %s", src);
        return NULL;
    }
    return ir_build_module(fe->sema, fe->tu);
}

/* The IR dump of src, as a malloc'd string. */
static inline char *ir_text_of(FrontEnd *fe, const char *src)
{
    IrModule *mod = front_end_ir(fe, src);
    if (!mod)
        return NULL;
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    if (!f) {
        test_fail(__FILE__, __LINE__, "cannot open a memory stream");
        return NULL;
    }
    ir_print(mod, f);
    fclose(f);
    return buf;
}

/* The IR dump of src after optimisation at the given level. */
static inline char *ir_text_opt(FrontEnd *fe, const char *src, int level)
{
    IrModule *mod = front_end_ir(fe, src);
    if (!mod)
        return NULL;
    ir_optimize(mod, level);
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    if (!f) {
        test_fail(__FILE__, __LINE__, "cannot open a memory stream");
        return NULL;
    }
    ir_print(mod, f);
    fclose(f);
    return buf;
}

/* The assembly of src, as a malloc'd string. */
static inline char *asm_text_of(FrontEnd *fe, const char *src)
{
    IrModule *mod = front_end_ir(fe, src);
    if (!mod)
        return NULL;
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    if (!f) {
        test_fail(__FILE__, __LINE__, "cannot open a memory stream");
        return NULL;
    }
    cg_emit_module(mod, f, fe->ctx->arena, &fe->ctx->diag);
    fclose(f);
    if (diag_has_errors(&fe->ctx->diag)) {
        test_fail(__FILE__, __LINE__, "code generation reported errors for: %s", src);
        free(buf);
        return NULL;
    }
    return buf;
}

#endif /* NCC_TESTLIB_TESTUTIL_H */
