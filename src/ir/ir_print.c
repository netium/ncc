/* Textual form of the intermediate representation. */
#include "ir/ir.h"

#include <string.h>

#include "util/strbuf.h"

const char *ir_op_str(IrOp op)
{
    switch (op) {
    case IR_NOP:
        return "nop";
    case IR_MOV:
        return "mov";
    case IR_LOAD:
        return "load";
    case IR_STORE:
        return "store";
    case IR_ADDR:
        return "addr";
    case IR_ADD:
        return "add";
    case IR_SUB:
        return "sub";
    case IR_MUL:
        return "mul";
    case IR_SDIV:
        return "sdiv";
    case IR_UDIV:
        return "udiv";
    case IR_SREM:
        return "srem";
    case IR_UREM:
        return "urem";
    case IR_AND:
        return "and";
    case IR_OR:
        return "or";
    case IR_XOR:
        return "xor";
    case IR_SHL:
        return "shl";
    case IR_LSHR:
        return "lshr";
    case IR_ASHR:
        return "ashr";
    case IR_NEG:
        return "neg";
    case IR_NOT:
        return "not";
    case IR_CMP:
        return "cmp";
    case IR_CONV:
        return "conv";
    case IR_JMP:
        return "jmp";
    case IR_BR:
        return "br";
    case IR_SWITCH:
        return "switch";
    case IR_RET:
        return "ret";
    case IR_CALL:
        return "call";
    case IR_ALLOCA:
        return "alloca";
    case IR_STACK_SAVE:
        return "stack_save";
    case IR_STACK_RESTORE:
        return "stack_restore";
    case IR_MEMCPY:
        return "memcpy";
    case IR_MEMSET:
        return "memset";
    case IR_VA_START:
        return "va_start";
    case IR_VA_ARG:
        return "va_arg";
    case IR_VA_END:
        return "va_end";
    case IR_VA_COPY:
        return "va_copy";
    }
    return "?";
}

const char *ir_mt_str(MachineType t)
{
    switch (t) {
    case MT_VOID:
        return "void";
    case MT_I8:
        return "i8";
    case MT_I16:
        return "i16";
    case MT_I32:
        return "i32";
    case MT_I64:
        return "i64";
    case MT_F32:
        return "f32";
    case MT_F64:
        return "f64";
    }
    return "?";
}

const char *ir_conv_str(IrConv c)
{
    switch (c) {
    case CV_TRUNC:
        return "trunc";
    case CV_SEXT:
        return "sext";
    case CV_ZEXT:
        return "zext";
    case CV_TO_BOOL:
        return "to_bool";
    case CV_F2SI:
        return "f2si";
    case CV_F2UI:
        return "f2ui";
    case CV_SI2F:
        return "si2f";
    case CV_UI2F:
        return "ui2f";
    case CV_FEXT:
        return "fext";
    case CV_FTRUNC:
        return "ftrunc";
    case CV_BITCAST:
        return "bitcast";
    case CV_PTR2INT:
        return "ptr2int";
    case CV_INT2PTR:
        return "int2ptr";
    }
    return "?";
}

const char *ir_cmp_str(IrCmp c)
{
    switch (c) {
    case CMP_EQ:
        return "eq";
    case CMP_NE:
        return "ne";
    case CMP_SLT:
        return "slt";
    case CMP_SLE:
        return "sle";
    case CMP_SGT:
        return "sgt";
    case CMP_SGE:
        return "sge";
    case CMP_ULT:
        return "ult";
    case CMP_ULE:
        return "ule";
    case CMP_UGT:
        return "ugt";
    case CMP_UGE:
        return "uge";
    }
    return "?";
}

static double imm_double(uint64_t bits, MachineType ty)
{
    if (ty == MT_F32) {
        float f;
        uint32_t b = (uint32_t)bits;
        memcpy(&f, &b, sizeof f);
        return (double)f;
    }
    double d;
    memcpy(&d, &bits, sizeof d);
    return d;
}

static void print_addr(StrBuf *sb, const IrAddr *a)
{
    sb_putc(sb, '[');
    switch (a->kind) {
    case ADDR_SLOT:
        sb_printf(sb, "slot%d", a->base);
        break;
    case ADDR_VREG:
        sb_printf(sb, "%%%d", a->base);
        break;
    case ADDR_GLOBAL:
        sb_printf(sb, "@%s", a->sym);
        break;
    }
    if (a->index >= 0)
        sb_printf(sb, " + %%%d*%u", a->index, a->scale);
    if (a->disp)
        sb_printf(sb, " %+lld", (long long)a->disp);
    sb_putc(sb, ']');
}

static void print_operand(StrBuf *sb, const IrOperand *o)
{
    switch (o->kind) {
    case OP_VREG:
        sb_printf(sb, "%%%d", o->vreg);
        break;
    case OP_IMM:
        if (o->ty == MT_F32 || o->ty == MT_F64)
            sb_printf(sb, "%g", imm_double(o->imm, o->ty));
        else
            sb_printf(sb, "%lld", (long long)o->imm);
        break;
    case OP_ADDR:
        print_addr(sb, &o->addr);
        break;
    }
}

static void print_inst(StrBuf *sb, const IrInst *in)
{
    sb_puts(sb, "    ");
    if (in->dst >= 0)
        sb_printf(sb, "%%%d = ", in->dst);
    sb_printf(sb, "%s", ir_op_str(in->op));
    if (in->op != IR_JMP && in->op != IR_RET && in->op != IR_NOP)
        sb_printf(sb, " %s", ir_mt_str(in->ty));
    switch (in->op) {
    case IR_MOV:
        sb_putc(sb, ' ');
        print_operand(sb, &in->a);
        break;
    case IR_LOAD:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        break;
    case IR_STORE:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        sb_puts(sb, ", ");
        print_operand(sb, &in->a);
        break;
    case IR_ADDR:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        break;
    case IR_ADD:
    case IR_SUB:
    case IR_MUL:
    case IR_SDIV:
    case IR_UDIV:
    case IR_SREM:
    case IR_UREM:
    case IR_AND:
    case IR_OR:
    case IR_XOR:
    case IR_SHL:
    case IR_LSHR:
    case IR_ASHR:
        sb_putc(sb, ' ');
        print_operand(sb, &in->a);
        sb_puts(sb, ", ");
        print_operand(sb, &in->b);
        break;
    case IR_NEG:
    case IR_NOT:
        sb_putc(sb, ' ');
        print_operand(sb, &in->a);
        break;
    case IR_CMP:
        sb_printf(sb, " %s ", ir_cmp_str(in->cmp));
        print_operand(sb, &in->a);
        sb_puts(sb, ", ");
        print_operand(sb, &in->b);
        break;
    case IR_CONV:
        sb_printf(sb, " %s ", ir_conv_str(in->conv));
        print_operand(sb, &in->a);
        break;
    case IR_JMP:
        sb_printf(sb, " bb%d", in->target);
        break;
    case IR_BR:
        sb_putc(sb, ' ');
        print_operand(sb, &in->a);
        sb_printf(sb, ", bb%d, bb%d", in->target, in->target2);
        break;
    case IR_SWITCH:
        sb_putc(sb, ' ');
        print_operand(sb, &in->a);
        sb_printf(sb, ", default bb%d, [", in->sw->default_block);
        for (size_t i = 0; i < in->sw->ncases; i++)
            sb_printf(sb, "%s%llu -> bb%d", i ? ", " : "",
                      (unsigned long long)in->sw->cases[i].value, in->sw->cases[i].block);
        sb_putc(sb, ']');
        break;
    case IR_RET:
        if (in->a.kind != OP_IMM || in->a.ty != MT_VOID) {
            sb_putc(sb, ' ');
            print_operand(sb, &in->a);
        }
        break;
    case IR_CALL: {
        const IrCall *c = in->call;
        sb_putc(sb, ' ');
        if (c->sym)
            sb_printf(sb, "@%s", c->sym);
        else
            print_operand(sb, &c->callee);
        sb_puts(sb, "(");
        for (size_t i = 0; i < c->nargs; i++) {
            if (i)
                sb_puts(sb, ", ");
            print_operand(sb, &c->args[i].op);
            if (c->args[i].is_aggregate)
                sb_printf(sb, " agg%llu", (unsigned long long)c->args[i].size);
        }
        sb_puts(sb, ")");
        if (c->ret_aggregate)
            sb_printf(sb, " -> slot%d", c->ret_slot);
        break;
    }
    case IR_ALLOCA:
        sb_putc(sb, ' ');
        print_operand(sb, &in->a);
        break;
    case IR_STACK_SAVE:
    case IR_STACK_RESTORE:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        break;
    case IR_MEMCPY:
    case IR_MEMSET:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        sb_puts(sb, ", ");
        print_operand(sb, in->op == IR_MEMCPY ? &in->b : &in->a);
        sb_printf(sb, ", %llu", (unsigned long long)in->size);
        break;
    case IR_VA_START:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        break;
    case IR_VA_ARG:
        sb_putc(sb, ' ');
        print_addr(sb, &in->addr);
        sb_printf(sb, ", size %llu", (unsigned long long)in->size);
        break;
    case IR_VA_END:
    case IR_VA_COPY:
    case IR_NOP:
        break;
    }
    if (in->flags & IR_VOLATILE)
        sb_puts(sb, " volatile");
    if (in->flags & IR_UNSIGNED)
        sb_puts(sb, " unsigned");
    sb_putc(sb, '\n');
}

static void print_global(StrBuf *sb, const IrGlobal *g)
{
    sb_printf(sb, "  global @%s : size %llu align %u", g->name, (unsigned long long)g->size,
              g->align);
    if (g->is_static)
        sb_puts(sb, " static");
    if (g->is_const)
        sb_puts(sb, " const");
    if (g->is_bss) {
        sb_puts(sb, " bss\n");
        return;
    }
    sb_puts(sb, " = ");
    for (size_t i = 0; i < vec_len(&g->bytes) && i < 64; i++)
        sb_printf(sb, "%02x", vec_get(&g->bytes, unsigned char, i));
    if (vec_len(&g->bytes) > 64)
        sb_puts(sb, "...");
    for (size_t i = 0; i < vec_len(&g->relocs); i++) {
        IrReloc *r = &vec_get(&g->relocs, IrReloc, i);
        sb_printf(sb, " [+%llu: @%s%+lld]", (unsigned long long)r->offset, r->sym,
                  (long long)r->addend);
    }
    sb_putc(sb, '\n');
}

static void print_func(StrBuf *sb, const IrFunc *fn)
{
    sb_printf(sb, "  func @%s(", fn->name);
    for (size_t i = 0; i < vec_len(&fn->params); i++) {
        int slot = vec_get(&fn->params, int, i);
        if (i)
            sb_puts(sb, ", ");
        sb_printf(sb, "slot%d", slot);
    }
    sb_puts(sb, ")");
    if (fn->ret_aggregate)
        sb_printf(sb, " -> agg%llu slot%d", (unsigned long long)fn->ret_size, fn->ret_slot);
    else
        sb_printf(sb, " -> %s", ir_mt_str(fn->ret_ty));
    if (fn->is_static)
        sb_puts(sb, " static");
    if (fn->is_variadic)
        sb_puts(sb, " variadic");
    sb_puts(sb, " {\n");
    for (size_t i = 0; i < vec_len(&fn->slots); i++) {
        IrSlot *s = &vec_get(&fn->slots, IrSlot, i);
        sb_printf(sb, "    ; slot%d %s size %llu align %u%s\n", (int)i,
                  s->name ? s->name : "", (unsigned long long)s->size, s->align,
                  s->is_param ? " param" : "");
    }
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        IrBlock *blk = &vec_get(&fn->blocks, IrBlock, i);
        sb_printf(sb, "  bb%d:\n", blk->id);
        for (size_t k = 0; k < vec_len(&blk->insts); k++)
            print_inst(sb, &vec_get(&blk->insts, IrInst, k));
    }
    sb_puts(sb, "  }\n");
}

void ir_print(const IrModule *mod, FILE *out)
{
    StrBuf sb;
    sb_init(&sb, mod->arena);
    sb_puts(&sb, "module {\n");
    for (size_t i = 0; i < vec_len(&mod->globals); i++)
        print_global(&sb, vec_get(&mod->globals, IrGlobal *, i));
    for (size_t i = 0; i < vec_len(&mod->funcs); i++)
        print_func(&sb, vec_get(&mod->funcs, IrFunc *, i));
    sb_puts(&sb, "}\n");
    fputs(sb_str(&sb), out);
}
