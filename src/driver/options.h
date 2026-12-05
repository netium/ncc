/* Command-line option parsing. */
#ifndef NCC_DRIVER_OPTIONS_H
#define NCC_DRIVER_OPTIONS_H

#include <stdbool.h>
#include <stdio.h>

#include "ctx.h"
#include "cpp/cpp.h"
#include "util/vec.h"

typedef enum {
    STAGE_PREPROCESS, /* -E */
    STAGE_SYNTAX,     /* -fsyntax-only */
    STAGE_ASM,        /* -S */
    STAGE_OBJECT,     /* -c */
    STAGE_LINK        /* default */
} Stage;

typedef enum { IN_C, IN_ASM, IN_OBJECT, IN_OTHER } InputKind;

typedef struct InputFile {
    const char *path; /* "-" means standard input */
    InputKind   kind;
} InputFile;

/* A -D or -U option, kept in command-line order. */
typedef struct CmdMacro {
    bool        is_undef;
    const char *text;
} CmdMacro;

typedef struct Options {
    Stage       stage;
    const char *output;
    Vec         inputs;       /* InputFile */
    Vec         include_dirs; /* IncludeDir */
    Vec         macros;       /* CmdMacro */
    Vec         pre_includes; /* const char * */
    Vec         linker_args;  /* const char * */
    bool        nostdinc;
    bool        no_trigraphs;
    bool        wall;
    bool        wextra;
    bool        werror;
    bool        no_warnings;
    unsigned    error_limit;
    bool        has_error_limit;
    bool        color;
    int         opt_level;
    bool        debug;
    bool        keep_comments;
    bool        no_line_markers;
    bool        dump_macros;
    bool        dump_tokens;
    bool        dump_ast;
    bool        dump_ir;
    bool        verbose;
    bool        dry_run;
    bool        want_help;
    bool        want_version;
} Options;

void        options_init(Options *o, Arena *arena);

/* Returns false when the command line is invalid. */
bool        options_parse(Options *o, int argc, char **argv, Arena *arena, Diag *diag);

void        options_usage(FILE *out);
const char *options_version(void);

#endif /* NCC_DRIVER_OPTIONS_H */
