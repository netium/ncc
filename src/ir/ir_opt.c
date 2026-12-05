/* Optimisation passes over the IR: constant folding, copy propagation, dead
   code elimination and a small peephole. `-O1` and `-O2` run them until
   nothing changes or three rounds have run; `-O0` runs nothing. */
#include "ir/ir.h"

#include <stdlib.h>
#include <string.h>

/* ---- value helpers ---- */

static unsigned mt_bits(MachineType t)
{
    switch (t) {
    case MT_I8:
        return 8;
    case MT_I16:
        return 16;
    case MT_I32:
        return 32;
    case MT_I64:
        return 64;
    case MT_F32:
        return 32;
    case MT_F64:
        return 64;
    default:
        return 64;
    }
}

static bool mt_is_float(MachineType t)
{
    return t == MT_F32 || t == MT_F64;
}

static uint64_t width_mask(MachineType t)
{
    unsigned bits = mt_bits(t);
    return bits >= 64 ? ~(uint64_t)0 : (((uint64_t)1 << bits) - 1);
}

static int64_t to_signed(uint64_t v, MachineType t)
{
    unsigned bits = mt_bits(t);
    uint64_t mask = width_mask(t);
    v &= mask;
    if (bits < 64 && (v & ((uint64_t)1 << (bits - 1))))
        return (int64_t)(v | ~mask);
    return (int64_t)v;
}

static double bits_to_double(uint64_t bits, MachineType t)
{
    if (t == MT_F32) {
        float f;
        uint32_t u = (uint32_t)bits;
        memcpy(&f, &u, sizeof f);
        return (double)f;
    }
    double d;
    memcpy(&d, &bits, sizeof d);
    return d;
}

static uint64_t double_to_bits(double d, MachineType t)
{
    if (t == MT_F32) {
        float f = (float)d;
        uint32_t u;
        memcpy(&u, &f, sizeof u);
        return u;
    }
    uint64_t u;
    memcpy(&u, &d, sizeof u);
    return u;
}

static IrOperand imm_operand(uint64_t bits, MachineType ty)
{
    IrOperand o;
    memset(&o, 0, sizeof o);
    o.kind = OP_IMM;
    o.ty = ty;
    o.imm = bits;
    return o;
}

/* Replaces an instruction with a move of a constant. */
static void replace_with_imm(IrInst *in, uint64_t bits, MachineType ty)
{
    in->op = IR_MOV;
    in->ty = ty;
    in->a = imm_operand(bits, ty);
    memset(&in->b, 0, sizeof in->b);
    memset(&in->addr, 0, sizeof in->addr);
    in->flags = 0;
    in->cmp = CMP_EQ;
    in->conv = CV_BITCAST;
    in->target = 0;
    in->target2 = 0;
    in->size = 0;
    in->align = 0;
    in->call = NULL;
    in->sw = NULL;
}

/* ---- constant folding ---- */

static bool fold_int_binop(IrOp op, MachineType ty, uint64_t a, uint64_t b, uint64_t *out)
{
    uint64_t mask = width_mask(ty);
    unsigned bits = mt_bits(ty);
    switch (op) {
    case IR_ADD:
        *out = (a + b) & mask;
        return true;
    case IR_SUB:
        *out = (a - b) & mask;
        return true;
    case IR_MUL:
        *out = (a * b) & mask;
        return true;
    case IR_AND:
        *out = (a & b) & mask;
        return true;
    case IR_OR:
        *out = (a | b) & mask;
        return true;
    case IR_XOR:
        *out = (a ^ b) & mask;
        return true;
    case IR_SHL:
        *out = bits >= 64 ? (a << (b & 63)) : ((a << (b % bits)) & mask);
        return true;
    case IR_LSHR:
        *out = bits >= 64 ? (a >> (b & 63)) : ((a & mask) >> (b % bits));
        return true;
    case IR_ASHR:
        *out = (uint64_t)(to_signed(a, ty) >> (bits >= 64 ? (b & 63) : (b % bits))) & mask;
        return true;
    case IR_SDIV: {
        int64_t x = to_signed(a, ty), y = to_signed(b, ty);
        if (y == 0)
            return false;
        *out = (uint64_t)(x / y) & mask;
        return true;
    }
    case IR_UDIV: {
        uint64_t x = a & mask, y = b & mask;
        if (y == 0)
            return false;
        *out = (x / y) & mask;
        return true;
    }
    case IR_SREM: {
        int64_t x = to_signed(a, ty), y = to_signed(b, ty);
        if (y == 0)
            return false;
        *out = (uint64_t)(x % y) & mask;
        return true;
    }
    case IR_UREM: {
        uint64_t x = a & mask, y = b & mask;
        if (y == 0)
            return false;
        *out = (x % y) & mask;
        return true;
    }
    default:
        return false;
    }
}

static bool fold_float_binop(IrOp op, MachineType ty, uint64_t a, uint64_t b, uint64_t *out)
{
    double x = bits_to_double(a, ty), y = bits_to_double(b, ty);
    double r;
    switch (op) {
    case IR_ADD:
        r = x + y;
        break;
    case IR_SUB:
        r = x - y;
        break;
    case IR_MUL:
        r = x * y;
        break;
    case IR_SDIV:
        if (y == 0.0)
            return false;
        r = x / y;
        break;
    default:
        return false;
    }
    *out = double_to_bits(r, ty);
    return true;
}

static bool fold_cmp(IrCmp cmp, MachineType ty, uint64_t a, uint64_t b, uint64_t *out)
{
    bool r;
    if (mt_is_float(ty)) {
        double x = bits_to_double(a, ty), y = bits_to_double(b, ty);
        switch (cmp) {
        case CMP_EQ:
            r = x == y;
            break;
        case CMP_NE:
            r = x != y;
            break;
        case CMP_SLT:
            r = x < y;
            break;
        case CMP_SLE:
            r = x <= y;
            break;
        case CMP_SGT:
            r = x > y;
            break;
        case CMP_SGE:
            r = x >= y;
            break;
        default:
            return false;
        }
    } else {
        int64_t sx = to_signed(a, ty), sy = to_signed(b, ty);
        uint64_t ux = a & width_mask(ty), uy = b & width_mask(ty);
        switch (cmp) {
        case CMP_EQ:
            r = ux == uy;
            break;
        case CMP_NE:
            r = ux != uy;
            break;
        case CMP_SLT:
            r = sx < sy;
            break;
        case CMP_SLE:
            r = sx <= sy;
            break;
        case CMP_SGT:
            r = sx > sy;
            break;
        case CMP_SGE:
            r = sx >= sy;
            break;
        case CMP_ULT:
            r = ux < uy;
            break;
        case CMP_ULE:
            r = ux <= uy;
            break;
        case CMP_UGT:
            r = ux > uy;
            break;
        case CMP_UGE:
            r = ux >= uy;
            break;
        default:
            return false;
        }
    }
    *out = r ? 1 : 0;
    return true;
}

static bool fold_conv(IrConv cv, MachineType from, MachineType to, uint64_t bits, uint64_t *out)
{
    switch (cv) {
    case CV_TRUNC:
        *out = bits & width_mask(to);
        return true;
    case CV_SEXT:
        *out = (uint64_t)to_signed(bits, from) & width_mask(to);
        return true;
    case CV_ZEXT:
        *out = bits & width_mask(from);
        return true;
    case CV_BITCAST:
    case CV_PTR2INT:
    case CV_INT2PTR:
        *out = bits;
        return true;
    case CV_TO_BOOL:
        if (mt_is_float(from))
            *out = bits_to_double(bits, from) != 0.0 ? 1 : 0;
        else
            *out = (bits & width_mask(from)) != 0 ? 1 : 0;
        return true;
    case CV_F2SI: {
        double d = bits_to_double(bits, from);
        *out = (uint64_t)(int64_t)d & width_mask(to);
        return true;
    }
    case CV_F2UI: {
        double d = bits_to_double(bits, from);
        if (d < 0)
            return false;
        *out = (uint64_t)d & width_mask(to);
        return true;
    }
    case CV_SI2F:
        *out = double_to_bits((double)to_signed(bits, from), to);
        return true;
    case CV_UI2F:
        *out = double_to_bits((double)(bits & width_mask(from)), to);
        return true;
    case CV_FEXT:
        *out = double_to_bits(bits_to_double(bits, from), to);
        return true;
    case CV_FTRUNC:
        *out = double_to_bits(bits_to_double(bits, from), to);
        return true;
    default:
        return false;
    }
}

/* Folds one instruction. Returns true when it changed. */
static bool fold_inst(IrInst *in)
{
    switch (in->op) {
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
    case IR_ASHR: {
        bool a_imm = in->a.kind == OP_IMM, b_imm = in->b.kind == OP_IMM;
        if (a_imm && b_imm) {
            uint64_t out = 0;
            bool ok = mt_is_float(in->ty)
                          ? fold_float_binop(in->op, in->ty, in->a.imm, in->b.imm, &out)
                          : fold_int_binop(in->op, in->ty, in->a.imm, in->b.imm, &out);
            if (!ok)
                return false;
            replace_with_imm(in, out, in->ty);
            return true;
        }
        if (mt_is_float(in->ty) || in->a.kind != OP_VREG)
            return false;
        /* algebraic identities */
        if (b_imm) {
            uint64_t mask = width_mask(in->ty);
            uint64_t b = in->b.imm & mask;
            bool ident = false;        /* the result is the left operand */
            bool const_result = false; /* the result is a constant */
            uint64_t value = 0;
            switch (in->op) {
            case IR_ADD:
            case IR_SUB:
            case IR_XOR:
            case IR_SHL:
            case IR_LSHR:
            case IR_ASHR:
                ident = b == 0;
                break;
            case IR_MUL:
            case IR_SDIV:
            case IR_UDIV:
                ident = b == 1;
                break;
            case IR_AND:
                if (b == 0) {
                    ident = true;
                    const_result = true;
                    value = 0;
                }
                break;
            case IR_OR:
                if (b == mask) {
                    ident = true;
                    const_result = true;
                    value = mask;
                }
                break;
            default:
                break;
            }
            if (!ident)
                return false;
            IrOperand keep = in->a;
            replace_with_imm(in, value, in->ty);
            if (!const_result)
                in->a = keep;
            return true;
        }
        return false;
    }
    case IR_NEG:
    case IR_NOT: {
        if (in->a.kind != OP_IMM)
            return false;
        uint64_t out;
        if (mt_is_float(in->ty)) {
            out = double_to_bits(-bits_to_double(in->a.imm, in->ty), in->ty);
        } else {
            out = (in->op == IR_NEG ? (uint64_t)0 - in->a.imm : ~in->a.imm) &
                  width_mask(in->ty);
        }
        replace_with_imm(in, out, in->ty);
        return true;
    }
    case IR_CMP: {
        if (in->a.kind != OP_IMM || in->b.kind != OP_IMM)
            return false;
        uint64_t out = 0;
        if (!fold_cmp(in->cmp, in->ty, in->a.imm, in->b.imm, &out))
            return false;
        replace_with_imm(in, out, MT_I32);
        return true;
    }
    case IR_CONV: {
        if (in->a.kind != OP_IMM)
            return false;
        uint64_t out = 0;
        if (!fold_conv(in->conv, in->a.ty, in->ty, in->a.imm, &out))
            return false;
        replace_with_imm(in, out, in->ty);
        return true;
    }
    case IR_BR: {
        if (in->a.kind != OP_IMM)
            return false;
        MachineType t = in->a.ty;
        bool taken;
        if (mt_is_float(t))
            taken = bits_to_double(in->a.imm, t) != 0.0;
        else
            taken = (in->a.imm & width_mask(t)) != 0;
        in->op = IR_JMP;
        in->target = taken ? in->target : in->target2;
        in->target2 = 0;
        return true;
    }
    case IR_SWITCH: {
        if (in->a.kind != OP_IMM || !in->sw)
            return false;
        const IrSwitch *sw = in->sw;
        uint64_t mask = width_mask(sw->ty);
        uint64_t v = in->a.imm & mask;
        int target = sw->default_block;
        for (size_t i = 0; i < sw->ncases; i++) {
            if ((sw->cases[i].value & mask) == v) {
                target = sw->cases[i].block;
                break;
            }
        }
        in->op = IR_JMP;
        in->target = target;
        in->sw = NULL;
        return true;
    }
    default:
        return false;
    }
}

/* ---- operand use ---- */

/* Unused operand slots are zeroed, which looks like virtual register 0, so
   each opcode declares which operands it actually reads. */
static bool reads_a(const IrInst *in);
static bool reads_b(const IrInst *in);
static bool reads_addr(const IrInst *in);

/* Replaces uses of a virtual register with the value it was copied from,
   within one block. */
static bool copy_propagate_block(IrFunc *fn, IrBlock *blk)
{
    int n = fn->num_vregs;
    if (n <= 0)
        return false;
    bool changed = false;
    /* copy_src[v] is the operand v was copied from, valid while nothing has
       redefined either of them. */
    IrOperand *copy_src = (IrOperand *)calloc((size_t)n, sizeof(IrOperand));
    bool *valid = (bool *)calloc((size_t)n, sizeof(bool));
    if (!copy_src || !valid) {
        free(copy_src);
        free(valid);
        return false;
    }

    for (size_t k = 0; k < vec_len(&blk->insts); k++) {
        IrInst *in = &vec_get(&blk->insts, IrInst, k);

        /* rewrite the operands, following chains of copies */
        IrOperand *ops[2] = { &in->a, &in->b };
        bool reads[2] = { reads_a(in), reads_b(in) };
        for (int i = 0; i < 2; i++) {
            IrOperand *o = ops[i];
            if (!reads[i] || o->kind != OP_VREG || o->vreg < 0 || o->vreg >= n ||
                !valid[o->vreg])
                continue;
            IrOperand src = copy_src[o->vreg];
            for (int guard = 0; guard < 16; guard++) {
                if (src.kind != OP_VREG || src.vreg < 0 || src.vreg >= n ||
                    !valid[src.vreg] || src.vreg == o->vreg)
                    break;
                src = copy_src[src.vreg];
            }
            if (src.kind == OP_VREG && src.vreg == o->vreg)
                continue;
            *o = src;
            changed = true;
        }
        if (reads_addr(in)) {
            if (in->addr.kind == ADDR_VREG && in->addr.base >= 0 && in->addr.base < n &&
                valid[in->addr.base] && copy_src[in->addr.base].kind == OP_VREG) {
                in->addr.base = copy_src[in->addr.base].vreg;
                changed = true;
            }
            if (in->addr.index >= 0 && in->addr.index < n && valid[in->addr.index] &&
                copy_src[in->addr.index].kind == OP_VREG) {
                in->addr.index = copy_src[in->addr.index].vreg;
                changed = true;
            }
        }

        /* record a new copy */
        if (in->op == IR_MOV && in->dst >= 0 && in->dst < n &&
            (in->a.kind == OP_VREG || in->a.kind == OP_IMM) &&
            !(in->a.kind == OP_VREG && in->a.vreg == in->dst)) {
            copy_src[in->dst] = in->a;
            valid[in->dst] = true;
            continue;
        }

        /* any other definition invalidates what depended on it */
        if (in->dst >= 0 && in->dst < n) {
            for (int v = 0; v < n; v++) {
                if (!valid[v])
                    continue;
                if (v == in->dst ||
                    (copy_src[v].kind == OP_VREG && copy_src[v].vreg == in->dst))
                    valid[v] = false;
            }
        }
    }
    free(copy_src);
    free(valid);
    return changed;
}

/* ---- dead code elimination ---- */

/* Unused operand slots are zeroed, which looks like virtual register 0, so
   each opcode declares which operands it actually reads. */
static bool reads_a(const IrInst *in)
{
    switch (in->op) {
    case IR_NOP:
    case IR_JMP:
    case IR_STACK_SAVE:
    case IR_STACK_RESTORE:
    case IR_VA_END:
    case IR_VA_COPY:
        return false;
    case IR_RET:
        return in->ty != MT_VOID;
    default:
        return true;
    }
}

static bool reads_b(const IrInst *in)
{
    switch (in->op) {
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
    case IR_CMP:
    case IR_MEMCPY:
    case IR_VA_ARG:
        return true;
    default:
        return false;
    }
}

static bool reads_addr(const IrInst *in)
{
    switch (in->op) {
    case IR_LOAD:
    case IR_STORE:
    case IR_ADDR:
    case IR_MEMCPY:
    case IR_MEMSET:
    case IR_STACK_SAVE:
    case IR_STACK_RESTORE:
    case IR_VA_START:
    case IR_VA_ARG:
        return true;
    default:
        return false;
    }
}

static void add_addr_uses(const IrAddr *a, int *counts)
{
    if (a->kind == ADDR_VREG && a->base >= 0)
        counts[a->base]++;
    if (a->index >= 0)
        counts[a->index]++;
}

static void add_operand_uses(const IrOperand *o, int *counts)
{
    if (o->kind == OP_VREG && o->vreg >= 0)
        counts[o->vreg]++;
    if (o->kind == OP_ADDR)
        add_addr_uses(&o->addr, counts);
}

static void count_uses(const IrFunc *fn, int *counts)
{
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        const IrBlock *blk = &vec_get(&fn->blocks, IrBlock, i);
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            const IrInst *in = &vec_get(&blk->insts, IrInst, k);
            if (reads_a(in))
                add_operand_uses(&in->a, counts);
            if (reads_b(in))
                add_operand_uses(&in->b, counts);
            if (reads_addr(in))
                add_addr_uses(&in->addr, counts);
            if (in->call) {
                add_operand_uses(&in->call->callee, counts);
                for (size_t a = 0; a < in->call->nargs; a++)
                    add_operand_uses(&in->call->args[a].op, counts);
            }
        }
    }
}

static bool is_pure(const IrInst *in)
{
    switch (in->op) {
    case IR_MOV:
    case IR_ADDR:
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
    case IR_NEG:
    case IR_NOT:
    case IR_CMP:
    case IR_CONV:
        return true;
    case IR_LOAD:
        return (in->flags & IR_VOLATILE) == 0;
    default:
        return false;
    }
}

/* Removes instructions whose results are never used. */
static bool eliminate_dead_code(IrFunc *fn)
{
    int n = fn->num_vregs;
    if (n <= 0)
        return false;
    int *counts = (int *)calloc((size_t)n, sizeof(int));
    if (!counts)
        return false;
    count_uses(fn, counts);

    bool changed = false;
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        IrBlock *blk = &vec_get(&fn->blocks, IrBlock, i);
        Vec out;
        vec_init(&out, fn->blocks.arena, sizeof(IrInst));
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            IrInst *in = &vec_get(&blk->insts, IrInst, k);
            if (in->dst >= 0 && in->dst < n && counts[in->dst] == 0 && is_pure(in)) {
                /* the operands are no longer used either */
                if (reads_a(in) && in->a.kind == OP_VREG && in->a.vreg >= 0 &&
                    in->a.vreg < n)
                    counts[in->a.vreg]--;
                if (reads_b(in) && in->b.kind == OP_VREG && in->b.vreg >= 0 &&
                    in->b.vreg < n)
                    counts[in->b.vreg]--;
                if (reads_addr(in)) {
                    if (in->addr.kind == ADDR_VREG && in->addr.base >= 0 && in->addr.base < n)
                        counts[in->addr.base]--;
                    if (in->addr.index >= 0 && in->addr.index < n)
                        counts[in->addr.index]--;
                }
                changed = true;
                continue;
            }
            vec_push_val(&out, IrInst, *in);
        }
        blk->insts = out;
    }
    free(counts);
    return changed;
}

/* Empties the blocks that cannot be reached from the entry. */
static bool remove_unreachable_blocks(IrFunc *fn)
{
    size_t nblocks = vec_len(&fn->blocks);
    if (nblocks == 0)
        return false;
    bool *reachable = (bool *)calloc(nblocks, sizeof(bool));
    if (!reachable)
        return false;
    int *stack = (int *)malloc(nblocks * sizeof(int));
    if (!stack) {
        free(reachable);
        return false;
    }
    size_t sp = 0;
    stack[sp++] = 0;
    reachable[0] = true;
#define MARK(t)                                                              \
    do {                                                                     \
        int _t = (t);                                                        \
        if (_t >= 0 && (size_t)_t < nblocks && !reachable[_t]) {             \
            reachable[_t] = true;                                            \
            stack[sp++] = _t;                                                 \
        }                                                                    \
    } while (0)

    while (sp > 0) {
        int b = stack[--sp];
        const IrBlock *blk = &vec_get(&fn->blocks, IrBlock, (size_t)b);
        if (vec_len(&blk->insts) == 0) {
            /* an empty block falls through to the next one */
            MARK(b + 1);
            continue;
        }
        const IrInst *last = &vec_get(&blk->insts, IrInst, vec_len(&blk->insts) - 1);
        switch (last->op) {
        case IR_JMP:
            MARK(last->target);
            break;
        case IR_BR:
            MARK(last->target);
            MARK(last->target2);
            break;
        case IR_SWITCH:
            if (last->sw) {
                MARK(last->sw->default_block);
                for (size_t i = 0; i < last->sw->ncases; i++)
                    MARK(last->sw->cases[i].block);
            }
            break;
        case IR_RET:
            break;
        default:
            /* no terminator: control falls through to the next block */
            MARK(b + 1);
            break;
        }
    }
#undef MARK
    bool changed = false;
    for (size_t i = 0; i < nblocks; i++) {
        if (reachable[i])
            continue;
        IrBlock *blk = &vec_get(&fn->blocks, IrBlock, i);
        if (vec_len(&blk->insts) > 0) {
            vec_clear(&blk->insts);
            changed = true;
        }
    }
    free(reachable);
    free(stack);
    return changed;
}

/* ---- peephole ---- */

static bool addr_equal(const IrAddr *a, const IrAddr *b)
{
    if (a->kind != b->kind)
        return false;
    if (a->kind == ADDR_VREG && a->base != b->base)
        return false;
    if (a->kind == ADDR_SLOT && a->base != b->base)
        return false;
    if (a->kind == ADDR_GLOBAL && a->sym != b->sym)
        return false;
    return a->index == b->index && a->scale == b->scale && a->disp == b->disp;
}

/* Removes `MOV x, x`, loads that repeat a store to the same address, and
   branches whose two targets agree. */
static bool peephole_block(IrFunc *fn, IrBlock *blk)
{
    bool changed = false;
    /* a store that is still visible: its address, value and type */
    bool have_store = false;
    IrAddr store_addr;
    IrOperand store_value;
    MachineType store_ty = MT_VOID;
    int store_base = -1, store_index = -1, store_value_vreg = -1;

    for (size_t k = 0; k < vec_len(&blk->insts); k++) {
        IrInst *in = &vec_get(&blk->insts, IrInst, k);

        if (in->op == IR_MOV && in->a.kind == OP_VREG && in->a.vreg == in->dst) {
            in->op = IR_NOP;
            changed = true;
            continue;
        }
        if (in->op == IR_BR && in->target == in->target2) {
            in->op = IR_JMP;
            in->target2 = 0;
            changed = true;
        }
        if (in->op == IR_LOAD && have_store && in->ty == store_ty &&
            (in->flags & IR_VOLATILE) == 0 && addr_equal(&in->addr, &store_addr) &&
            store_value.kind != OP_ADDR) {
            IrOperand v = store_value;
            in->op = IR_MOV;
            in->a = v;
            in->b = imm_operand(0, MT_VOID);
            memset(&in->addr, 0, sizeof in->addr);
            changed = true;
            continue;
        }

        /* does this instruction invalidate the remembered store? */
        if (have_store) {
            bool invalid = in->op == IR_STORE || in->op == IR_CALL || in->op == IR_MEMCPY ||
                           in->op == IR_MEMSET || in->op == IR_ALLOCA ||
                           in->op == IR_VA_ARG || in->op == IR_VA_START;
            if (!invalid && in->dst >= 0 &&
                (in->dst == store_base || in->dst == store_index ||
                 in->dst == store_value_vreg))
                invalid = true;
            if (invalid)
                have_store = false;
        }

        if (in->op == IR_STORE && (in->flags & IR_VOLATILE) == 0) {
            have_store = true;
            store_addr = in->addr;
            store_value = in->a;
            store_ty = in->ty;
            store_base = in->addr.kind == ADDR_VREG ? in->addr.base : -1;
            store_index = in->addr.index;
            store_value_vreg = in->a.kind == OP_VREG ? in->a.vreg : -1;
        }
    }

    /* drop the instructions that became no-ops */
    if (changed) {
        Vec out;
        vec_init(&out, fn->blocks.arena, sizeof(IrInst));
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            IrInst *in = &vec_get(&blk->insts, IrInst, k);
            if (in->op == IR_NOP)
                continue;
            vec_push_val(&out, IrInst, *in);
        }
        blk->insts = out;
    }
    return changed;
}

/* Retargets a jump whose destination only jumps somewhere else. */
static bool simplify_jumps(IrFunc *fn)
{
    bool changed = false;
    size_t nblocks = vec_len(&fn->blocks);
    for (size_t i = 0; i < nblocks; i++) {
        IrBlock *blk = &vec_get(&fn->blocks, IrBlock, i);
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            IrInst *in = &vec_get(&blk->insts, IrInst, k);
            int *targets[2] = { NULL, NULL };
            int ntargets = 0;
            if (in->op == IR_JMP) {
                targets[ntargets++] = &in->target;
            } else if (in->op == IR_BR) {
                targets[ntargets++] = &in->target;
                targets[ntargets++] = &in->target2;
            } else {
                continue;
            }
            for (int t = 0; t < ntargets; t++) {
                int target = *targets[t];
                if (target < 0 || (size_t)target >= nblocks || (size_t)target == i)
                    continue;
                const IrBlock *dest = &vec_get(&fn->blocks, IrBlock, (size_t)target);
                if (vec_len(&dest->insts) != 1)
                    continue;
                const IrInst *only = &vec_get(&dest->insts, IrInst, 0);
                if (only->op != IR_JMP || only->target == target)
                    continue;
                *targets[t] = only->target;
                changed = true;
            }
        }
    }
    return changed;
}

/* ---- driver ---- */

static bool run_round(IrFunc *fn)
{
    bool changed = false;
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        IrBlock *blk = &vec_get(&fn->blocks, IrBlock, i);
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            IrInst *in = &vec_get(&blk->insts, IrInst, k);
            if (fold_inst(in))
                changed = true;
        }
    }
    for (size_t i = 0; i < vec_len(&fn->blocks); i++)
        if (copy_propagate_block(fn, &vec_get(&fn->blocks, IrBlock, i)))
            changed = true;
    if (eliminate_dead_code(fn))
        changed = true;
    if (remove_unreachable_blocks(fn))
        changed = true;
    for (size_t i = 0; i < vec_len(&fn->blocks); i++)
        if (peephole_block(fn, &vec_get(&fn->blocks, IrBlock, i)))
            changed = true;
    if (simplify_jumps(fn))
        changed = true;
    return changed;
}

void ir_optimize(IrModule *mod, int level)
{
    if (!mod || level <= 0)
        return;
    for (size_t i = 0; i < vec_len(&mod->funcs); i++) {
        IrFunc *fn = vec_get(&mod->funcs, IrFunc *, i);
        for (int round = 0; round < 3; round++)
            if (!run_round(fn))
                break;
    }
}
