/* Code generation: IR module to x86-64 assembly. */
#ifndef NCC_CODEGEN_CG_H
#define NCC_CODEGEN_CG_H

#include <stdbool.h>
#include <stdio.h>

#include "diag/diag.h"
#include "ir/ir.h"
#include "util/arena.h"

/* Writes the assembly for the module. Returns false when a diagnostic was
   reported. */
bool cg_emit_module(const IrModule *mod, FILE *out, Arena *arena, Diag *diag);

#endif /* NCC_CODEGEN_CG_H */
