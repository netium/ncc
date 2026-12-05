/* Per-translation-unit context: allocator, interning, sources, diagnostics. */
#ifndef NCC_CTX_H
#define NCC_CTX_H

#include <stdbool.h>
#include <stdio.h>

#include "diag/diag.h"
#include "diag/source.h"
#include "util/arena.h"
#include "util/intern.h"

typedef struct CompilerContext {
    Arena       *arena;
    InternTable  intern;
    SrcMgr       src;
    Diag         diag;
    bool         trigraphs;
} CompilerContext;

CompilerContext *ctx_create(FILE *diag_out);
void             ctx_destroy(CompilerContext *ctx);

#endif /* NCC_CTX_H */
