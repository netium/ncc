#include "driver/options.h"

#include <stdlib.h>
#include <string.h>

#define NCC_VERSION "0.1.0"

void options_init(Options *o, Arena *arena)
{
    memset(o, 0, sizeof *o);
    o->stage = STAGE_LINK;
    vec_init(&o->inputs, arena, sizeof(InputFile));
    vec_init(&o->include_dirs, arena, sizeof(IncludeDir));
    vec_init(&o->macros, arena, sizeof(CmdMacro));
    vec_init(&o->pre_includes, arena, sizeof(const char *));
    vec_init(&o->linker_args, arena, sizeof(const char *));
}

const char *options_version(void)
{
    return "ncc " NCC_VERSION;
}

static InputKind input_kind(const char *path)
{
    if (strcmp(path, "-") == 0)
        return IN_C;
    const char *dot = strrchr(path, '.');
    if (!dot)
        return IN_OTHER;
    if (strcmp(dot, ".c") == 0)
        return IN_C;
    if (strcmp(dot, ".s") == 0 || strcmp(dot, ".S") == 0)
        return IN_ASM;
    if (strcmp(dot, ".o") == 0)
        return IN_OBJECT;
    return IN_OTHER;
}

static void add_input(Options *o, const char *path)
{
    InputFile f;
    f.path = path;
    f.kind = input_kind(path);
    vec_push_val(&o->inputs, InputFile, f);
}

static void add_macro(Options *o, bool is_undef, const char *text)
{
    CmdMacro m;
    m.is_undef = is_undef;
    m.text = text;
    vec_push_val(&o->macros, CmdMacro, m);
}

static void add_include(Options *o, const char *dir, IncludeKind kind)
{
    IncludeDir d;
    d.path = dir;
    d.kind = kind;
    vec_push_val(&o->include_dirs, IncludeDir, d);
}

/* Value of an option: the rest of the current argument, or the next one. */
static const char *opt_value(const char *rest, int *i, int argc, char **argv,
                             bool *ok, const char *arg, Diag *diag)
{
    if (*rest)
        return rest;
    if (*i + 1 < argc)
        return argv[++(*i)];
    diag_report(diag, ERR_OPTION_ARG, SRC_LOC_NONE, arg);
    *ok = false;
    return NULL;
}

static bool parse_error_limit(Options *o, const char *val)
{
    char *end = NULL;
    unsigned long n = strtoul(val, &end, 10);
    if (!end || *end != '\0')
        return false;
    o->error_limit = (unsigned)n;
    o->has_error_limit = true;
    return true;
}

static bool check_std(const char *val, Diag *diag)
{
    if (strcmp(val, "c99") == 0 || strcmp(val, "gnu99") == 0 || strcmp(val, "c9x") == 0 ||
        strcmp(val, "gnu9x") == 0 || strcmp(val, "iso9899:1999") == 0)
        return true;
    diag_report(diag, ERR_BAD_STD, SRC_LOC_NONE, val);
    return false;
}

bool options_parse(Options *o, int argc, char **argv, Arena *arena, Diag *diag)
{
    bool ok = true;
    bool only_files = false;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (only_files || a[0] != '-' || a[1] == '\0') {
            add_input(o, a);
            continue;
        }
        if (strcmp(a, "--") == 0) {
            only_files = true;
            continue;
        }

        if (a[1] == '-') {
            const char *name = a + 2;
            const char *eq = strchr(name, '=');
            size_t nlen = eq ? (size_t)(eq - name) : strlen(name);
            const char *val = eq ? eq + 1 : NULL;
#define IS(s) (nlen == strlen(s) && strncmp(name, (s), nlen) == 0)
            if (IS("help")) {
                o->want_help = true;
            } else if (IS("version")) {
                o->want_version = true;
            } else if (IS("verbose")) {
                o->verbose = true;
            } else if (IS("fsyntax-only")) {
                o->stage = STAGE_SYNTAX;
            } else if (IS("nostdinc")) {
                o->nostdinc = true;
            } else if (IS("no-trigraphs") || IS("fno-trigraphs")) {
                o->no_trigraphs = true;
            } else if (IS("fcolor-diagnostics")) {
                o->color = true;
            } else if (IS("dump-tokens")) {
                o->dump_tokens = true;
            } else if (IS("dump-ast")) {
                o->dump_ast = true;
            } else if (IS("dump-ir")) {
                o->dump_ir = true;
            } else if (IS("ferror-limit")) {
                if (!val || !parse_error_limit(o, val)) {
                    diag_report(diag, ERR_OPTION_ARG, SRC_LOC_NONE, a);
                    ok = false;
                }
            } else {
                diag_report(diag, ERR_UNKNOWN_OPTION, SRC_LOC_NONE, a);
                ok = false;
            }
#undef IS
            continue;
        }

        const char *s = a + 1;
        if (strcmp(s, "include") == 0) {
            const char *v = opt_value("", &i, argc, argv, &ok, a, diag);
            if (v)
                vec_push_val(&o->pre_includes, const char *, v);
        } else if (strcmp(s, "iquote") == 0) {
            const char *v = opt_value("", &i, argc, argv, &ok, a, diag);
            if (v)
                add_include(o, v, INC_QUOTE);
        } else if (strcmp(s, "arch") == 0) {
            const char *v = opt_value("", &i, argc, argv, &ok, a, diag);
            if (v && strcmp(v, "x86_64") != 0) {
                diag_report(diag, ERR_UNSUPPORTED_OPTION, SRC_LOC_NONE, a);
                ok = false;
            }
        } else if (strncmp(s, "std=", 4) == 0) {
            if (!check_std(s + 4, diag))
                ok = false;
        } else if (strcmp(s, "ansi") == 0) {
            /* accepted as an alias for -std=c99 */
        } else if (strncmp(s, "ferror-limit=", 13) == 0) {
            if (!parse_error_limit(o, s + 13)) {
                diag_report(diag, ERR_OPTION_ARG, SRC_LOC_NONE, a);
                ok = false;
            }
        } else if (strcmp(s, "fno-trigraphs") == 0) {
            o->no_trigraphs = true;
        } else if (strcmp(s, "fcolor-diagnostics") == 0) {
            o->color = true;
        } else if (strcmp(s, "fsyntax-only") == 0) {
            o->stage = STAGE_SYNTAX;
        } else if (strcmp(s, "nostdinc") == 0) {
            o->nostdinc = true;
        } else if (strcmp(s, "nostdlib") == 0) {
            vec_push_val(&o->linker_args, const char *, a);
        } else if (strcmp(s, "static") == 0) {
            vec_push_val(&o->linker_args, const char *, a);
        } else if (strcmp(s, "shared") == 0) {
            diag_report(diag, ERR_UNSUPPORTED_OPTION, SRC_LOC_NONE, a);
            ok = false;
        } else if (strcmp(s, "dump-tokens") == 0) {
            o->dump_tokens = true;
        } else if (strcmp(s, "dump-ast") == 0) {
            o->dump_ast = true;
        } else if (strcmp(s, "dump-ir") == 0) {
            o->dump_ir = true;
        } else if (strcmp(s, "dM") == 0) {
            o->dump_macros = true;
        } else if (strcmp(s, "Wall") == 0) {
            o->wall = true;
        } else if (strcmp(s, "Wextra") == 0) {
            o->wextra = true;
        } else if (strcmp(s, "Werror") == 0) {
            o->werror = true;
        } else if (strncmp(s, "Wl,", 3) == 0) {
            vec_push_val(&o->linker_args, const char *, a);
        } else if (strcmp(s, "###") == 0) {
            o->dry_run = true;
        } else if (s[0] == 'M') {
            diag_report(diag, ERR_UNSUPPORTED_OPTION, SRC_LOC_NONE, a);
            ok = false;
        } else {
            bool consumed = false;
            for (const char *p = s; *p && !consumed; p++) {
                char c = *p;
                const char *v = NULL;
                switch (c) {
                case 'o':
                    v = opt_value(p + 1, &i, argc, argv, &ok, a, diag);
                    if (v)
                        o->output = v;
                    consumed = true;
                    break;
                case 'c':
                    o->stage = STAGE_OBJECT;
                    break;
                case 'S':
                    o->stage = STAGE_ASM;
                    break;
                case 'E':
                    o->stage = STAGE_PREPROCESS;
                    break;
                case 'I':
                    v = opt_value(p + 1, &i, argc, argv, &ok, a, diag);
                    if (v)
                        add_include(o, v, INC_ANGLE);
                    consumed = true;
                    break;
                case 'D':
                    v = opt_value(p + 1, &i, argc, argv, &ok, a, diag);
                    if (v)
                        add_macro(o, false, v);
                    consumed = true;
                    break;
                case 'U':
                    v = opt_value(p + 1, &i, argc, argv, &ok, a, diag);
                    if (v)
                        add_macro(o, true, v);
                    consumed = true;
                    break;
                case 'L':
                case 'l':
                    if (p[1]) {
                        vec_push_val(&o->linker_args, const char *, a);
                    } else {
                        v = opt_value("", &i, argc, argv, &ok, a, diag);
                        if (v)
                            vec_push_val(&o->linker_args, const char *,
                                         arena_printf(arena, "-%c%s", c, v));
                    }
                    consumed = true;
                    break;
                case 'P':
                    o->no_line_markers = true;
                    break;
                case 'C':
                    o->keep_comments = true;
                    break;
                case 'v':
                    o->verbose = true;
                    break;
                case 'w':
                    o->no_warnings = true;
                    break;
                case 'g':
                    o->debug = true;
                    break;
                case 'O': {
                    char lvl = p[1];
                    if (lvl == '\0' || lvl == '1')
                        o->opt_level = 1;
                    else if (lvl == '0')
                        o->opt_level = 0;
                    else if (lvl == '2' || lvl == '3' || lvl == 's')
                        o->opt_level = 1;
                    else {
                        diag_report(diag, ERR_UNKNOWN_OPTION, SRC_LOC_NONE, a);
                        ok = false;
                    }
                    if (lvl != '\0' && p[2] != '\0') {
                        diag_report(diag, ERR_UNKNOWN_OPTION, SRC_LOC_NONE, a);
                        ok = false;
                    }
                    consumed = true;
                    break;
                }
                default:
                    diag_report(diag, ERR_UNKNOWN_OPTION, SRC_LOC_NONE, a);
                    ok = false;
                    consumed = true;
                    break;
                }
            }
        }
    }
    return ok;
}

void options_usage(FILE *out)
{
    fputs(
        "usage: ncc [options] file...\n"
        "\n"
        "Overall:\n"
        "  -o <file>            place the output in <file>\n"
        "  -c                   compile and assemble, do not link\n"
        "  -S                   compile only, emit assembly\n"
        "  -E                   preprocess only\n"
        "  -fsyntax-only        parse and check only\n"
        "  --help, --version    show this help / the version\n"
        "  -v, -###             show the commands run / show them without running\n"
        "\n"
        "Preprocessor:\n"
        "  -I <dir>             add an include search directory\n"
        "  -iquote <dir>        add a directory searched only for \"...\" includes\n"
        "  -D <name>[=<value>]  predefine a macro\n"
        "  -U <name>            undefine a macro\n"
        "  -include <file>      process <file> before the main source file\n"
        "  -nostdinc            do not search the bundled include directory\n"
        "  -P, -C               no line markers / keep comments (with -E)\n"
        "  -dM                  print the macro table (with -E)\n"
        "\n"
        "Language and diagnostics:\n"
        "  -std=c99             select the language standard (c99, gnu99)\n"
        "  -fno-trigraphs       disable trigraph replacement\n"
        "  -Wall, -Wextra       enable warnings\n"
        "  -Werror              turn warnings into errors\n"
        "  -w                   suppress warnings\n"
        "  -ferror-limit=<n>    stop after <n> errors (default 20)\n"
        "  -fcolor-diagnostics  colourise diagnostics\n"
        "\n"
        "Code generation:\n"
        "  -O0, -O1, -O2        optimisation level (default -O0)\n"
        "  -g                   accepted; debug information is not emitted yet\n"
        "  -dump-tokens         print the token stream\n"
        "  -dump-ast            print the typed syntax tree\n"
        "  -dump-ir             print the intermediate representation\n"
        "\n"
        "Linking:\n"
        "  -l<lib>, -L<dir>, -Wl,<arg>, -static, -nostdlib   passed to the linker\n"
        "  -arch x86_64         target architecture (only x86_64 is supported)\n"
        "\n"
        "Environment:\n"
        "  NCC_CC               assembler and linker program (default: cc)\n"
        "  NCC_INCLUDE_DIR      bundled include directory\n"
        "\n"
        "Exit status: 0 success, 1 compilation or link failure, 2 usage error.\n",
        out);
}
