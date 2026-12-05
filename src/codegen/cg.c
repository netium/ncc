/* Code generation driver: data, then each function through selection,
   register allocation and emission. */
#include "codegen/cg.h"

#include <string.h>

#include "codegen/mach.h"
#include "util/strbuf.h"

static unsigned align_log2(unsigned a)
{
    unsigned n = 0;
    if (a == 0)
        return 0;
    while ((1u << n) < a)
        n++;
    return n;
}

static void emit_global(StrBuf *sb, const IrGlobal *g)
{
    bool has_relocs = vec_len(&g->relocs) > 0;
    const char *section;
    if (g->is_bss)
        section = "__DATA,__bss";
    else if (g->is_string && !g->is_wide)
        section = "__TEXT,__cstring";
    else if (g->is_string || g->is_const)
        section = has_relocs ? "__DATA,__const" : "__TEXT,__const";
    else
        section = "__DATA,__data";

    sb_printf(sb, "    .section %s\n", section);
    if (!g->is_static)
        sb_printf(sb, "    .globl _%s\n", g->name);
    sb_printf(sb, "    .p2align %u\n", align_log2(g->align));
    sb_printf(sb, "_%s:\n", g->name);
    if (g->is_bss) {
        sb_printf(sb, "    .zero %llu\n", (unsigned long long)g->size);
        return;
    }

    size_t n = vec_len(&g->bytes);
    size_t nrel = vec_len(&g->relocs);
    size_t rel = 0;
    size_t off = 0;
    while (off < n) {
        if (rel < nrel && vec_get(&g->relocs, IrReloc, rel).offset == off) {
            IrReloc *r = &vec_get(&g->relocs, IrReloc, rel);
            sb_printf(sb, "    .quad _%s%+lld\n", r->sym, (long long)r->addend);
            off += 8;
            rel++;
            continue;
        }
        size_t end = n;
        if (rel < nrel && vec_get(&g->relocs, IrReloc, rel).offset < end)
            end = (size_t)vec_get(&g->relocs, IrReloc, rel).offset;
        if (end - off > 16)
            end = off + 16;
        sb_puts(sb, "    .byte ");
        for (size_t k = off; k < end; k++)
            sb_printf(sb, "%s%u", k > off ? "," : "",
                      (unsigned)vec_get(&g->bytes, unsigned char, k));
        sb_putc(sb, '\n');
        off = end;
    }
    if (off < g->size)
        sb_printf(sb, "    .zero %llu\n", (unsigned long long)(g->size - off));
}

bool cg_emit_module(const IrModule *mod, FILE *out, Arena *arena, Diag *diag)
{
    StrBuf sb;
    sb_init(&sb, arena);
    for (size_t i = 0; i < vec_len(&mod->globals); i++)
        emit_global(&sb, vec_get(&mod->globals, IrGlobal *, i));
    fputs(sb_str(&sb), out);

    int label_counter = 0;
    for (size_t i = 0; i < vec_len(&mod->funcs); i++) {
        MFunc mf;
        memset(&mf, 0, sizeof mf);
        mf.fn = vec_get(&mod->funcs, IrFunc *, i);
        mf.mod = mod;
        mf.arena = arena;
        mf.diag = diag;
        vec_init(&mf.vreg_reg, arena, sizeof(Reg));
        vec_init(&mf.vreg_spill, arena, sizeof(int));
        vec_init(&mf.vreg_class, arena, sizeof(RegClass));
        vec_init(&mf.spill_off, arena, sizeof(int64_t));
        vec_init(&mf.used_callee_saved, arena, sizeof(Reg));
        vec_init(&mf.const_pool, arena, sizeof(ConstEntry));
        vec_init(&mf.jump_tables, arena, sizeof(JumpTable));
        vec_init(&mf.syms, arena, sizeof(const char *));
        vec_init(&mf.blocks, arena, sizeof(MBlock));
        mf.next_label = label_counter; /* labels are unique in the file */
        isel_function(&mf);
        regalloc_function(&mf);
        emit_function(&mf, out);
        label_counter = mf.next_label;
    }
    return !diag_has_errors(diag);
}
