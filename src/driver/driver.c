#include "driver/driver.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ast/ast_print.h"
#include "codegen/cg.h"
#include "ir/ir.h"
#include "cpp/cpp.h"
#include "driver/options.h"
#include "lex/lexer.h"
#include "parse/parser.h"
#include "platform/platform.h"
#include "sema/sema.h"
#include "util/strbuf.h"

#ifndef NCC_PREFIX
#define NCC_PREFIX "/usr/local"
#endif

typedef struct Driver {
    CompilerContext *ctx;
    Options         *opts;
    const char      *include_dir;
    Vec              temps;   /* const char * */
    Vec              objects; /* const char * */
    int              temp_counter;
    int              status;
    bool             input_error;
} Driver;

extern void _exit(int status);

static Driver *g_driver;

/* ---- temporary files ---- */

static void drv_cleanup_temps(Driver *d)
{
    for (size_t i = 0; i < vec_len(&d->temps); i++)
        remove(vec_get(&d->temps, const char *, i));
    d->temps.len = 0;
}

static void drv_interrupt_handler(int sig)
{
    (void)sig;
    if (g_driver)
        drv_cleanup_temps(g_driver);
    _exit(130);
}

static const char *drv_temp(Driver *d, const char *suffix)
{
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp)
        tmp = "/tmp";
    const char *path = arena_printf(d->ctx->arena, "%s/ncc-%d-%d%s", tmp,
                                    plat_getpid(), d->temp_counter++, suffix);
    vec_push_val(&d->temps, const char *, path);
    return path;
}

/* ---- output helpers ---- */

static FILE *drv_open_out(const char *path)
{
    /* NULL and "-" both mean the standard output */
    if (!path || strcmp(path, "-") == 0)
        return stdout;
    FILE *f = fopen(path, "wb");
    if (!f)
        fprintf(stderr, "ncc: error: cannot open '%s': %s\n", path, strerror(errno));
    return f;
}

static void drv_close_out(FILE *f, const char *path)
{
    if (f && f != stdout)
        fclose(f);
    (void)path;
}

static char *drv_read_stdin(size_t *len)
{
    size_t cap = 8192, n = 0;
    char *buf = (char *)malloc(cap);
    if (!buf)
        return NULL;
    for (;;) {
        if (n == cap) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                return NULL;
            }
            buf = nb;
        }
        size_t r = fread(buf + n, 1, cap - n, stdin);
        n += r;
        if (r == 0)
            break;
    }
    *len = n;
    return buf;
}

/* ---- bundled include directory ---- */

/* Collapses "." and ".." segments so that the path is stable. */
static const char *drv_normalize(Arena *arena, const char *path)
{
    Vec parts;
    vec_init(&parts, arena, sizeof(const char *));
    const char *p = path;
    bool absolute = *p == '/';
    while (*p) {
        while (*p == '/')
            p++;
        const char *start = p;
        while (*p && *p != '/')
            p++;
        size_t len = (size_t)(p - start);
        if (len == 0)
            continue;
        if (len == 1 && start[0] == '.')
            continue;
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (vec_len(&parts) > 0 &&
                strcmp(vec_last(&parts, const char *), "..") != 0) {
                parts.len--;
                continue;
            }
        }
        vec_push_val(&parts, const char *, arena_strndup(arena, start, len));
    }
    StrBuf sb;
    sb_init(&sb, arena);
    for (size_t i = 0; i < vec_len(&parts); i++) {
        if (absolute || i > 0)
            sb_putc(&sb, '/');
        sb_puts(&sb, vec_get(&parts, const char *, i));
    }
    if (sb.len == 0)
        sb_puts(&sb, absolute ? "/" : ".");
    return sb_str(&sb);
}

/* Uses a path relative to the working directory when possible, so that the
   line markers of the preprocessed output do not depend on where the
   compiler was built. */
static const char *drv_relativize(Arena *arena, const char *path)
{
    char cwd[4096];
    if (!getcwd(cwd, sizeof cwd))
        return path;
    size_t n = strlen(cwd);
    while (n > 1 && cwd[n - 1] == '/')
        n--;
    if (strncmp(path, cwd, n) != 0 || (path[n] != '/' && path[n] != '\0'))
        return path;
    const char *rel = path + n;
    while (*rel == '/')
        rel++;
    return *rel ? arena_strdup(arena, rel) : path;
}

static const char *drv_find_include_dir(Driver *d)
{
    if (d->opts->nostdinc)
        return NULL;
    Arena *arena = d->ctx->arena;
    const char *env = getenv("NCC_INCLUDE_DIR");
    if (env && *env)
        return arena_strdup(arena, env);
    char buf[4096];
    if (plat_exe_dir(buf, sizeof buf)) {
        /* build/ncc, build/asan/ncc and an installed <prefix>/bin/ncc */
        static const char *const rel[] = { "../include", "../../include", "include" };
        for (size_t i = 0; i < sizeof rel / sizeof rel[0]; i++) {
            const char *cand = arena_printf(arena, "%s%s", buf, rel[i]);
            const char *probe = arena_printf(arena, "%s/stddef.h", cand);
            if (plat_file_exists(probe))
                return drv_relativize(arena, drv_normalize(arena, cand));
        }
    }
    const char *cand = arena_printf(arena, "%s/include", NCC_PREFIX);
    const char *probe = arena_printf(arena, "%s/stddef.h", cand);
    if (plat_file_exists(probe))
        return cand;
    return NULL;
}

/* ---- preprocessor setup ---- */

static Cpp *drv_make_cpp(Driver *d)
{
    Options *o = d->opts;
    CppOptions co;
    memset(&co, 0, sizeof co);
    co.sys_include_dir = d->include_dir;
    co.trigraphs = !o->no_trigraphs;
    co.keep_comments = o->keep_comments && o->stage == STAGE_PREPROCESS;
    vec_init(&co.defines, d->ctx->arena, sizeof(const char *));
    vec_init(&co.undefs, d->ctx->arena, sizeof(const char *));
    vec_init(&co.pre_includes, d->ctx->arena, sizeof(const char *));
    vec_init(&co.include_dirs, d->ctx->arena, sizeof(IncludeDir));
    for (size_t i = 0; i < vec_len(&o->include_dirs); i++)
        vec_push_val(&co.include_dirs, IncludeDir,
                     vec_get(&o->include_dirs, IncludeDir, i));
    for (size_t i = 0; i < vec_len(&o->pre_includes); i++)
        vec_push_val(&co.pre_includes, const char *,
                     vec_get(&o->pre_includes, const char *, i));

    Cpp *cpp = cpp_create(d->ctx, &co);
    cpp_add_predefined(cpp);
    for (size_t i = 0; i < vec_len(&o->macros); i++) {
        CmdMacro *m = &vec_get(&o->macros, CmdMacro, i);
        if (m->is_undef)
            cpp_add_undef(cpp, m->text);
        else
            cpp_add_define(cpp, m->text);
    }
    return cpp;
}

/* ---- stages ---- */

static bool drv_load_input(Driver *d, const InputFile *in, uint32_t *file_id)
{
    if (strcmp(in->path, "-") == 0) {
        size_t len = 0;
        char *buf = drv_read_stdin(&len);
        if (!buf) {
            fprintf(stderr, "ncc: error: cannot read standard input\n");
            d->input_error = true;
            return false;
        }
        *file_id = src_add_buffer(&d->ctx->src, "<stdin>", buf, len);
        free(buf);
        return true;
    }
    if (!src_add_file(&d->ctx->src, in->path, in->path, file_id, &d->ctx->diag)) {
        d->input_error = true;
        return false;
    }
    return true;
}

static void drv_dump_tokens(Driver *d, const Token *toks, size_t n, FILE *out)
{
    for (size_t i = 0; i < n; i++) {
        const Token *t = &toks[i];
        if (t->kind == TK_EOF)
            break;
        const char *file;
        unsigned line, col;
        src_locate(&d->ctx->src, t->loc, &file, &line, &col);
        fprintf(out, "%s:%u:%u: %s", file ? file : "<unknown>", line, col,
                token_kind_str(t->kind));
        if (t->kind == TK_PUNCT)
            fprintf(out, " '%s'", punct_str((Punct)t->id));
        else if (t->kind == TK_IDENT && t->id != 0)
            fprintf(out, " '%s' keyword %s", t->text, keyword_str((Keyword)t->id));
        else
            fprintf(out, " '%.*s'", (int)t->len, t->text);
        if (t->flags & TF_MACRO)
            fputs(" (macro)", out);
        fputc('\n', out);
    }
}

static bool drv_preprocess(Driver *d, const InputFile *in, const char *out_path)
{
    uint32_t file_id = 0;
    if (!drv_load_input(d, in, &file_id))
        return false;
    Cpp *cpp = drv_make_cpp(d);
    size_t n = 0;
    Token *toks = cpp_run(cpp, file_id, &n);
    if (diag_has_errors(&d->ctx->diag))
        return false;

    FILE *out = drv_open_out(out_path);
    if (!out)
        return false;
    if (d->opts->dump_macros) {
        cpp_dump_macros(cpp, out);
    } else {
        if (d->opts->dump_tokens) {
            drv_dump_tokens(d, toks, n, out);
        } else {
            CppWriteOptions wo;
            wo.line_markers = !d->opts->no_line_markers;
            wo.comments = d->opts->keep_comments;
            cpp_write(cpp, out, toks, n, &wo);
        }
    }
    drv_close_out(out, out_path);
    return true;
}

/* Runs the front end: preprocess, convert, parse, check. */
static bool drv_front_end(Driver *d, const InputFile *in, TranslationUnit **tu_out,
                          Sema **sema_out)
{
    uint32_t file_id = 0;
    if (!drv_load_input(d, in, &file_id))
        return false;
    Cpp *cpp = drv_make_cpp(d);
    size_t n = 0;
    Token *pp = cpp_run(cpp, file_id, &n);
    if (diag_has_errors(&d->ctx->diag))
        return false;

    size_t nt = 0;
    Token *toks = lex_convert(d->ctx->arena, &d->ctx->diag, pp, n, &nt);
    if (d->opts->dump_tokens) {
        FILE *out = drv_open_out(NULL);
        if (!out)
            return false;
        drv_dump_tokens(d, toks, nt, out);
        drv_close_out(out, NULL);
        *tu_out = NULL;
        *sema_out = NULL;
        return true; /* the dump replaces the rest of the pipeline */
    }
    if (diag_has_errors(&d->ctx->diag))
        return false;

    Parser *p = parser_create(d->ctx, toks, nt);
    TranslationUnit *tu = parse_translation_unit(p);
    if (diag_has_errors(&d->ctx->diag))
        return false;

    Sema *sema = sema_create(d->ctx, tu);
    bool ok = sema_check(sema);
    if (d->opts->dump_ast) {
        StrBuf sb;
        sb_init(&sb, d->ctx->arena);
        ast_print(&sb, tu, d->ctx->arena);
        FILE *out = drv_open_out(NULL);
        if (out) {
            fputs(sb_str(&sb), out);
            drv_close_out(out, NULL);
        }
        *tu_out = tu;
        *sema_out = sema;
        return true; /* the dump replaces the rest of the pipeline */
    }
    *tu_out = tu;
    *sema_out = sema;
    return ok;
}

static bool drv_assemble(Driver *d, const char *asm_path, const char *obj_path);

static bool drv_codegen(Driver *d, IrModule *mod, const char *asm_path)
{
    FILE *out = drv_open_out(asm_path);
    if (!out)
        return false;
    bool ok = cg_emit_module(mod, out, d->ctx->arena, &d->ctx->diag);
    drv_close_out(out, asm_path);
    return ok && !diag_has_errors(&d->ctx->diag);
}

static bool drv_compile_c(Driver *d, const InputFile *in, const char *out_path)
{
    if (d->opts->stage == STAGE_PREPROCESS)
        return drv_preprocess(d, in, out_path);

    TranslationUnit *tu = NULL;
    Sema *sema = NULL;
    if (!drv_front_end(d, in, &tu, &sema))
        return false;
    if (d->opts->stage == STAGE_SYNTAX || d->opts->dump_tokens || d->opts->dump_ast)
        return true;

    IrModule *mod = ir_build_module(sema, tu);
    if (diag_has_errors(&d->ctx->diag))
        return false;
    ir_optimize(mod, d->opts->opt_level);
    if (d->opts->dump_ir) {
        FILE *out = drv_open_out(NULL);
        if (!out)
            return false;
        ir_print(mod, out);
        drv_close_out(out, NULL);
        return true;
    }

    if (d->opts->stage == STAGE_ASM)
        return drv_codegen(d, mod, out_path);

    const char *asm_path = drv_temp(d, ".s");
    if (!drv_codegen(d, mod, asm_path))
        return false;
    const char *obj_path = d->opts->stage == STAGE_OBJECT ? out_path : drv_temp(d, ".o");
    if (!drv_assemble(d, asm_path, obj_path))
        return false;
    if (d->opts->stage == STAGE_LINK)
        vec_push_val(&d->objects, const char *, obj_path);
    return true;
}

/* ---- external tools ---- */

static bool drv_run_tool(Driver *d, char *const argv[])
{
    if (d->opts->verbose || d->opts->dry_run) {
        for (size_t i = 0; argv[i]; i++)
            fprintf(stderr, "%s%s", i ? " " : "", argv[i]);
        fputc('\n', stderr);
    }
    if (d->opts->dry_run)
        return true;
    int status = plat_run(argv);
    if (status != 0) {
        if (status < 0)
            diag_report(&d->ctx->diag, ERR_TOOL, SRC_LOC_NONE, argv[0],
                        "could not be started");
        else
            diag_report(&d->ctx->diag, ERR_TOOL_FAILED, SRC_LOC_NONE, argv[0], status);
        return false;
    }
    return true;
}

static const char *drv_tool(void)
{
    const char *cc = getenv("NCC_CC");
    if (cc && *cc)
        return cc;
    return "cc";
}

static bool drv_assemble(Driver *d, const char *asm_path, const char *obj_path)
{
    Vec v;
    vec_init(&v, d->ctx->arena, sizeof(char *));
    vec_push_val(&v, char *, (char *)drv_tool());
    vec_push_val(&v, char *, (char *)"-arch");
    vec_push_val(&v, char *, (char *)"x86_64");
    vec_push_val(&v, char *, (char *)"-c");
    vec_push_val(&v, char *, (char *)asm_path);
    vec_push_val(&v, char *, (char *)"-o");
    vec_push_val(&v, char *, (char *)obj_path);
    vec_push_val(&v, char *, NULL);
    return drv_run_tool(d, vec_data(&v, char *));
}

static bool drv_link(Driver *d, const char *out_path)
{
    Vec v;
    vec_init(&v, d->ctx->arena, sizeof(char *));
    vec_push_val(&v, char *, (char *)drv_tool());
    vec_push_val(&v, char *, (char *)"-arch");
    vec_push_val(&v, char *, (char *)"x86_64");
    for (size_t i = 0; i < vec_len(&d->objects); i++)
        vec_push_val(&v, char *, (char *)vec_get(&d->objects, const char *, i));
    for (size_t i = 0; i < vec_len(&d->opts->linker_args); i++)
        vec_push_val(&v, char *, (char *)vec_get(&d->opts->linker_args, const char *, i));
    vec_push_val(&v, char *, (char *)"-o");
    vec_push_val(&v, char *, (char *)out_path);
    vec_push_val(&v, char *, NULL);
    return drv_run_tool(d, vec_data(&v, char *));
}

/* ---- driver ---- */

static const char *drv_base_name(Arena *arena, const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base)
        return arena_strdup(arena, base);
    return arena_strndup(arena, base, (size_t)(dot - base));
}

static int drv_run(Driver *d)
{
    Options *o = d->opts;
    Arena *arena = d->ctx->arena;
    size_t ninputs = vec_len(&o->inputs);

    if (o->output && ninputs > 1 && o->stage != STAGE_LINK) {
        const char *mode = o->stage == STAGE_PREPROCESS ? "-E"
                            : (o->stage == STAGE_ASM ? "-S" : "-c");
        diag_report(&d->ctx->diag, ERR_OUT_MULTIPLE, SRC_LOC_NONE, mode);
        return 2;
    }

    for (size_t i = 0; i < ninputs; i++) {
        InputFile *in = &vec_get(&o->inputs, InputFile, i);
        switch (in->kind) {
        case IN_C: {
            const char *out = NULL;
            if (o->stage == STAGE_PREPROCESS) {
                out = o->output;
            } else if (o->stage == STAGE_SYNTAX) {
                out = NULL;
            } else if (o->stage == STAGE_ASM) {
                out = o->output ? o->output
                                : arena_printf(arena, "%s.s", drv_base_name(arena, in->path));
            } else if (o->stage == STAGE_OBJECT) {
                out = o->output ? o->output
                                : arena_printf(arena, "%s.o", drv_base_name(arena, in->path));
            }
            if (!drv_compile_c(d, in, out))
                d->status = 1;
            break;
        }
        case IN_ASM: {
            if (o->stage == STAGE_PREPROCESS || o->stage == STAGE_SYNTAX ||
                o->stage == STAGE_ASM)
                break;
            const char *obj = o->stage == STAGE_OBJECT
                                  ? (o->output ? o->output
                                               : arena_printf(arena, "%s.o",
                                                              drv_base_name(arena, in->path)))
                                  : drv_temp(d, ".o");
            if (!drv_assemble(d, in->path, obj))
                d->status = 1;
            else if (o->stage == STAGE_LINK)
                vec_push_val(&d->objects, const char *, obj);
            break;
        }
        case IN_OBJECT:
        case IN_OTHER:
            if (o->stage == STAGE_LINK)
                vec_push_val(&d->objects, const char *, in->path);
            break;
        }
    }

    bool dump_only = o->dump_tokens || o->dump_ast || o->dump_ir;
    if (o->stage == STAGE_LINK && !dump_only && d->status == 0) {
        const char *out = o->output ? o->output : "a.out";
        if (!drv_link(d, out))
            d->status = 1;
    }
    drv_cleanup_temps(d);
    if (d->input_error)
        return 2;
    return d->status;
}

int drv_main(int argc, char **argv)
{
    plat_on_signal(drv_interrupt_handler);

    CompilerContext *ctx = ctx_create(stderr);
    Options opts;
    options_init(&opts, ctx->arena);
    if (!options_parse(&opts, argc, argv, ctx->arena, &ctx->diag)) {
        ctx_destroy(ctx);
        return 2;
    }
    if (opts.want_help) {
        options_usage(stdout);
        ctx_destroy(ctx);
        return 0;
    }
    if (opts.want_version) {
        printf("%s\n", options_version());
        ctx_destroy(ctx);
        return 0;
    }
    if (vec_len(&opts.inputs) == 0) {
        diag_report(&ctx->diag, ERR_NO_INPUT, SRC_LOC_NONE);
        ctx_destroy(ctx);
        return 2;
    }

    ctx->diag.wall = opts.wall;
    ctx->diag.wextra = opts.wextra;
    ctx->diag.werror = opts.werror;
    ctx->diag.no_warnings = opts.no_warnings;
    if (opts.has_error_limit)
        ctx->diag.error_limit = opts.error_limit;
    ctx->trigraphs = !opts.no_trigraphs;

    Driver d;
    memset(&d, 0, sizeof d);
    d.ctx = ctx;
    d.opts = &opts;
    d.status = 0;
    vec_init(&d.temps, ctx->arena, sizeof(const char *));
    vec_init(&d.objects, ctx->arena, sizeof(const char *));
    d.include_dir = drv_find_include_dir(&d);
    g_driver = &d;

    int status = drv_run(&d);
    g_driver = NULL;
    ctx_destroy(ctx);
    return status;
}
