#include "ctx.h"

#include <stdlib.h>

CompilerContext *ctx_create(FILE *diag_out)
{
    CompilerContext *ctx = (CompilerContext *)calloc(1, sizeof *ctx);
    if (!ctx)
        return NULL;
    ctx->arena = arena_create(0);
    intern_init(&ctx->intern, ctx->arena);
    src_init(&ctx->src, ctx->arena);
    diag_init(&ctx->diag, ctx->arena, &ctx->src, diag_out);
    ctx->trigraphs = true;
    return ctx;
}

void ctx_destroy(CompilerContext *ctx)
{
    if (!ctx)
        return;
    arena_destroy(ctx->arena);
    free(ctx);
}
