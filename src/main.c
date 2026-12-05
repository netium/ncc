#include "ctx.h"

/* Replaced by the real driver entry point once src/driver exists. */
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    CompilerContext *ctx = ctx_create(stderr);
    ctx_destroy(ctx);
    return 0;
}
