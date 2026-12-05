/* C preprocessor: macro expansion, directives, includes, #if evaluation. */
#ifndef NCC_CPP_CPP_H
#define NCC_CPP_CPP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "ctx.h"
#include "lex/token.h"
#include "util/vec.h"

typedef enum { INC_QUOTE, INC_ANGLE, INC_SYSTEM } IncludeKind;

typedef struct IncludeDir {
    const char *path;
    IncludeKind kind;
} IncludeDir;

typedef struct CppOptions {
    const char *sys_include_dir; /* bundled include directory, NULL for none */
    bool        trigraphs;
    bool        keep_comments;
    Vec         defines;      /* const char *: "NAME" or "NAME=VALUE" */
    Vec         undefs;       /* const char * */
    Vec         pre_includes; /* const char * */
    Vec         include_dirs; /* IncludeDir */
} CppOptions;

typedef struct CppWriteOptions {
    bool line_markers;
    bool comments;
} CppWriteOptions;

typedef struct Cpp Cpp;

Cpp  *cpp_create(CompilerContext *ctx, const CppOptions *opts);

/* The diagnostics sink the preprocessor reports through. */
Diag *cpp_diag(Cpp *cpp);

/* Upper bound on the tokens one top-level token fetch may produce by macro
   expansion. Defaults to 1000000. */
void cpp_set_expand_budget(Cpp *cpp, long tokens);

/* -D: "NAME", "NAME=VALUE" or "NAME(params)=VALUE". */
bool cpp_add_define(Cpp *cpp, const char *text);
bool cpp_add_undef(Cpp *cpp, const char *name);
bool cpp_add_predefined(Cpp *cpp);
bool cpp_add_include_dir(Cpp *cpp, const char *dir, IncludeKind kind);

/* Preprocesses a file already registered with the source manager. Returns an
   array of pp-tokens; the last one is TK_EOF. */
Token *cpp_run(Cpp *cpp, uint32_t file_id, size_t *count);

/* -E output. */
void cpp_write(const Cpp *cpp, FILE *out, const Token *toks, size_t n,
               const CppWriteOptions *o);

/* -dM output. */
void cpp_dump_macros(const Cpp *cpp, FILE *out);

/* Paths of every file read, in the order they were opened (-M). */
const Vec *cpp_included_files(const Cpp *cpp);

/* Evaluates a controlling expression over tokens that have already been
   macro-expanded and had `defined` applied. */
bool cpp_eval_cond(Cpp *cpp, Token *toks, size_t n, SrcLoc loc, bool *result);

#endif /* NCC_CPP_CPP_H */
