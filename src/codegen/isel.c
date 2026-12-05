/* Instruction selection: IR to x86-64 machine instructions. */
#include "codegen/mach.h"

#include <stdlib.h>
#include <string.h>

static unsigned mt_size(MachineType t)
{
    switch (t) {
    case MT_I8:
        return 1;
    case MT_I16:
        return 2;
    case MT_I32:
        return 4;
    case MT_I64:
        return 8;
    case MT_F32:
        return 4;
    case MT_F64:
        return 8;
    default:
        return 8;
    }
}

/* ---- operand constructors ---- */

static MOperand m_base(void)
{
    MOperand m;
    memset(&m, 0, sizeof m);
    m.reg = REG_NONE;
    m.index_reg = REG_NONE;
    m.index_vreg = -1;
    m.scale = 1;
    m.label = -1;
    m.vreg = -1;
    return m;
}

MOperand m_vreg(int vreg)
{
    MOperand m = m_base();
    m.kind = MOP_VREG;
    m.vreg = vreg;
    return m;
}

MOperand m_reg(Reg r)
{
    MOperand m = m_base();
    m.kind = MOP_REG;
    m.reg = r;
    return m;
}

MOperand m_imm(uint64_t v)
{
    MOperand m = m_base();
    m.kind = MOP_IMM;
    m.imm = v;
    return m;
}

MOperand m_sym(const char *s)
{
    MOperand m = m_base();
    m.kind = MOP_SYM;
    m.sym = s;
    return m;
}

MOperand m_label(int l)
{
    MOperand m = m_base();
    m.kind = MOP_LABEL;
    m.label = l;
    return m;
}

MOperand m_mem(Reg base, int64_t disp)
{
    MOperand m = m_base();
    m.kind = MOP_MEM;
    m.reg = base;
    m.disp = disp;
    return m;
}

MOperand m_mem_vreg(int base_vreg, int index_vreg, unsigned scale, int64_t disp)
{
    MOperand m = m_base();
    m.kind = MOP_MEM;
    m.vreg = base_vreg;
    m.index_vreg = index_vreg;
    m.scale = scale ? scale : 1;
    m.disp = disp;
    return m;
}

MOperand m_none(void)
{
    return m_base();
}

/* ---- helpers ---- */

static MInst *emit_at(MFunc *mf, MOp op, unsigned size, SrcLoc loc)
{
    MBlock *blk = &vec_get(&mf->blocks, MBlock, (size_t)mf->cur_block);
    MInst *in = (MInst *)vec_push(&blk->insts);
    memset(in, 0, sizeof *in);
    in->op = op;
    in->size = size;
    in->loc = loc;
    in->label = -1;
    return in;
}

static int new_vreg(MFunc *mf, RegClass cls)
{
    int v = mf->num_vregs++;
    vec_push_val(&mf->vreg_class, RegClass, cls);
    vec_push_val(&mf->vreg_reg, Reg, REG_NONE);
    vec_push_val(&mf->vreg_spill, int, -1);
    return v;
}

static int new_mblock(MFunc *mf)
{
    MBlock *blk = (MBlock *)vec_push(&mf->blocks);
    vec_init(&blk->insts, mf->arena, sizeof(MInst));
    blk->label = mf->next_label++;
    blk->reachable = true;
    return (int)vec_len(&mf->blocks) - 1;
}

static bool block_has_terminator(MFunc *mf)
{
    MBlock *blk = &vec_get(&mf->blocks, MBlock, (size_t)mf->cur_block);
    if (vec_len(&blk->insts) == 0)
        return false;
    MInst *last = &vec_get(&blk->insts, MInst, vec_len(&blk->insts) - 1);
    return last->op == M_JMP || last->op == M_JCC || last->op == M_RET;
}

static int label_of(MFunc *mf, int block)
{
    return vec_get(&mf->blocks, MBlock, (size_t)block).label;
}

static MOperand addr_add(MOperand m, int64_t disp)
{
    m.disp += disp;
    return m;
}

/* Whether the symbol is defined in this translation unit. */
static bool sym_is_defined(const MFunc *mf, const char *sym)
{
    if (!mf->mod || !sym)
        return false;
    for (size_t i = 0; i < vec_len(&mf->mod->globals); i++) {
        const IrGlobal *g = vec_get(&mf->mod->globals, IrGlobal *, i);
        if (g->name && strcmp(g->name, sym) == 0)
            return true;
    }
    return false;
}

/* The address of a global object. An object that is defined elsewhere is
   reached through the GOT, which is the only form the Mach-O linker accepts
   for data that lives in a dynamic library. */
static MOperand addr_of(MFunc *mf, const IrAddr *a, SrcLoc loc)
{
    MOperand m = m_base();
    m.kind = MOP_MEM;
    m.scale = a->scale ? a->scale : 1;
    switch (a->kind) {
    case ADDR_SLOT:
        m.reg = RBP;
        m.disp = frame_slot_offset(&mf->frame, a->base) + a->disp;
        break;
    case ADDR_VREG:
        m.vreg = a->base;
        m.disp = a->disp;
        break;
    case ADDR_GLOBAL:
        if (sym_is_defined(mf, a->sym)) {
            m.sym = a->sym;
            m.disp = a->disp;
        } else {
            int v = new_vreg(mf, REG_GPR);
            MInst *got = emit_at(mf, M_GOTPCREL, 8, loc);
            got->dst = m_vreg(v);
            got->sym = a->sym;
            m.vreg = v;
            m.disp = a->disp;
        }
        break;
    }
    if (a->index >= 0)
        m.index_vreg = a->index;
    return m;
}

static MOperand operand_of(MFunc *mf, const IrOperand *o, SrcLoc loc)
{
    switch (o->kind) {
    case OP_VREG:
        return m_vreg(o->vreg);
    case OP_IMM:
        return m_imm(o->imm);
    case OP_ADDR:
        return addr_of(mf, &o->addr, loc);
    }
    return m_none();
}

static MOperand float_const(MFunc *mf, uint64_t bits, unsigned size)
{
    for (size_t i = 0; i < vec_len(&mf->const_pool); i++) {
        ConstEntry *e = &vec_get(&mf->const_pool, ConstEntry, i);
        if (e->bits == bits && e->size == size) {
            MOperand m = m_base();
            m.kind = MOP_MEM;
            m.label = e->label;
            return m;
        }
    }
    ConstEntry *e = (ConstEntry *)vec_push(&mf->const_pool);
    e->bits = bits;
    e->size = size;
    e->label = mf->next_label++;
    MOperand m = m_base();
    m.kind = MOP_MEM;
    m.label = e->label;
    return m;
}

static MOperand float_const(MFunc *mf, uint64_t bits, unsigned size);
static void emit_mov(MFunc *mf, MOperand dst, MOperand src, unsigned size, SrcLoc loc);

/* The value of an IR operand: an address operand becomes a register. */
static MOperand value_of(MFunc *mf, const IrOperand *o, SrcLoc loc)
{
    if (o->kind == OP_ADDR) {
        MOperand a = addr_of(mf, &o->addr, loc);
        int v = new_vreg(mf, REG_GPR);
        MInst *m = emit_at(mf, M_LEA, 8, loc);
        m->dst = m_vreg(v);
        m->a = a;
        return m_vreg(v);
    }
    if (o->kind == OP_IMM && (o->ty == MT_F32 || o->ty == MT_F64)) {
        /* floating constants live in the constant pool */
        int v = new_vreg(mf, REG_XMM);
        MInst *m = emit_at(mf, o->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(o->ty), loc);
        m->dst = m_vreg(v);
        m->a = float_const(mf, o->imm, mt_size(o->ty));
        return m_vreg(v);
    }
    return operand_of(mf, o, loc);
}

/* An immediate that does not fit a 32-bit signed field must be
   materialised in a register. */
static MOperand imm_fits(MFunc *mf, MOperand m, unsigned size, SrcLoc loc)
{
    if (m.kind != MOP_IMM || size < 8)
        return m;
    int64_t v = (int64_t)m.imm;
    if (v >= INT32_MIN && v <= INT32_MAX)
        return m;
    emit_mov(mf, m_reg(R11), m, 8, loc);
    return m_reg(R11);
}

/* The address itself, as a register value. */
/* The widest move that x86 can encode for the bytes that remain. */
static unsigned chunk_size(uint64_t remaining)
{
    if (remaining >= 8)
        return 8;
    if (remaining >= 4)
        return 4;
    if (remaining >= 2)
        return 2;
    return 1;
}

/* Copies size bytes between two memory operands through %r10. */
static void copy_bytes(MFunc *mf, MOperand dst, MOperand src, uint64_t size, SrcLoc loc)
{
    for (uint64_t off = 0; off < size;) {
        unsigned chunk = chunk_size(size - off);
        MInst *m = emit_at(mf, M_MOV, chunk, loc);
        m->dst = m_reg(R10);
        m->a = addr_add(src, (int64_t)off);
        m = emit_at(mf, M_MOV, chunk, loc);
        m->dst = addr_add(dst, (int64_t)off);
        m->a = m_reg(R10);
        off += chunk;
    }
}

/* Loads up to eight bytes into a register, zero-extended. The pieces of a
   partial eightbyte cannot be moved into a register directly, so they are
   shifted into place. */
static MOperand load_eightbyte(MFunc *mf, MOperand src, uint64_t size, SrcLoc loc)
{
    if (size > 8)
        size = 8;
    int v = new_vreg(mf, REG_GPR);
    for (uint64_t off = 0; off < size;) {
        unsigned chunk = chunk_size(size - off);
        MInst *ld = emit_at(mf, M_MOVZX, chunk, loc);
        ld->a = addr_add(src, (int64_t)off);
        ld->b = m_imm(8);
        if (off == 0) {
            ld->dst = m_vreg(v);
        } else {
            ld->dst = m_reg(R10);
            MInst *sh = emit_at(mf, M_SHL, 8, loc);
            sh->dst = m_reg(R10);
            sh->a = m_imm(8 * off);
            MInst *or_ = emit_at(mf, M_OR, 8, loc);
            or_->dst = m_vreg(v);
            or_->a = m_reg(R10);
        }
        off += chunk;
    }
    return m_vreg(v);
}

/* Stores the low bytes of a register into memory. Only the first piece can
   use the register as it is; the others need a shifted copy. */
static void store_reg_bytes(MFunc *mf, MOperand dst, Reg r, uint64_t size, SrcLoc loc)
{
    for (uint64_t off = 0; off < size;) {
        unsigned chunk = chunk_size(size - off);
        MOperand src = m_reg(r);
        if (off > 0) {
            MInst *mv = emit_at(mf, M_MOV, 8, loc);
            mv->dst = m_reg(R10);
            mv->a = m_reg(r);
            MInst *sh = emit_at(mf, M_SHR_IMM, 8, loc);
            sh->dst = m_reg(R10);
            sh->a = m_imm(8 * off);
            src = m_reg(R10);
        }
        MInst *m = emit_at(mf, M_MOV, chunk, loc);
        m->dst = addr_add(dst, (int64_t)off);
        m->a = src;
        off += chunk;
    }
}

/* Stores a repeated byte pattern. */
static void fill_bytes(MFunc *mf, MOperand dst, uint64_t value, uint64_t size, SrcLoc loc)
{
    for (uint64_t off = 0; off < size;) {
        unsigned chunk = chunk_size(size - off);
        MInst *m = emit_at(mf, M_MOV, chunk, loc);
        m->dst = addr_add(dst, (int64_t)off);
        m->a = m_imm(chunk >= 8 ? value : (value & ((1ull << (8 * chunk)) - 1)));
        off += chunk;
    }
}

static MOperand addr_to_reg(MFunc *mf, MOperand a, SrcLoc loc)
{
    if (a.kind == MOP_MEM) {
        int v = new_vreg(mf, REG_GPR);
        MInst *m = emit_at(mf, M_LEA, 8, loc);
        m->dst = m_vreg(v);
        m->a = a;
        return m_vreg(v);
    }
    return a;
}

/* Forces an operand into a register: an immediate cannot be compared with
   another immediate. */
static MOperand to_reg_operand(MFunc *mf, MOperand m, unsigned size, SrcLoc loc)
{
    if (m.kind != MOP_IMM)
        return m;
    emit_mov(mf, m_reg(R10), m, size, loc);
    return m_reg(R10);
}

static bool is_float_mt(MachineType t)
{
    return t == MT_F32 || t == MT_F64;
}

/* The value of an operand at a given width. The type declared for an operand
   is not always the type of the virtual register behind it, so the register
   type decides: a narrower value is extended explicitly and a wider one is
   truncated. */
static MOperand value_sized(MFunc *mf, const IrOperand *o, MachineType want, unsigned flags,
                            SrcLoc loc)
{
    MOperand m = value_of(mf, o, loc);
    if (m.kind != MOP_VREG || is_float_mt(want))
        return m;
    if (m.vreg >= mf->fn->num_vregs)
        return m; /* a temporary created here: already the right width */
    MachineType have_mt = vec_get(&mf->fn->vreg_types, MachineType, (size_t)m.vreg);
    if (is_float_mt(have_mt))
        return m;
    unsigned have = mt_size(have_mt);
    unsigned to = mt_size(want);
    if (have == to)
        return m;
    int v = new_vreg(mf, REG_GPR);
    if (have > to) {
        emit_mov(mf, m_vreg(v), m, to, loc);
        return m_vreg(v);
    }
    if ((flags & IR_UNSIGNED) && have == 4 && to == 8) {
        emit_mov(mf, m_vreg(v), m, 4, loc); /* a 32-bit move zero-extends */
        return m_vreg(v);
    }
    unsigned wide = to < 4 ? 4 : to;
    MInst *in = emit_at(mf, (flags & IR_UNSIGNED) ? M_MOVZX : M_MOVSX, have, loc);
    in->dst = m_vreg(v);
    in->a = m;
    in->b = m_imm(wide);
    return m_vreg(v);
}

/* The width an integer operation is performed at: narrow types are widened
   to 32 bits, which is what the hardware prefers. */
static MachineType int_op_type(MachineType t)
{
    return mt_size(t) < 4 ? MT_I32 : t;
}

static CondCode cond_for(IrCmp c)
{
    switch (c) {
    case CMP_EQ:
        return CC_E;
    case CMP_NE:
        return CC_NE;
    case CMP_SLT:
        return CC_L;
    case CMP_SLE:
        return CC_LE;
    case CMP_SGT:
        return CC_G;
    case CMP_SGE:
        return CC_GE;
    case CMP_ULT:
        return CC_B;
    case CMP_ULE:
        return CC_BE;
    case CMP_UGT:
        return CC_A;
    case CMP_UGE:
        return CC_AE;
    }
    return CC_E;
}

static void emit_mov(MFunc *mf, MOperand dst, MOperand src, unsigned size, SrcLoc loc)
{
    MInst *m = emit_at(mf, M_MOV, size, loc);
    m->dst = dst;
    m->a = src;
}

/* ---- conversions ---- */

static void sel_conv(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    MOperand a = value_of(mf, &in->a, loc);
    /* the type of the source register decides the conversion */
    MachineType from_mt = in->a.ty;
    if (in->a.kind == OP_VREG && in->a.vreg < mf->fn->num_vregs)
        from_mt = vec_get(&mf->fn->vreg_types, MachineType, (size_t)in->a.vreg);
    if (a.kind != MOP_VREG) {
        /* materialise the immediate so that the conversion reads a register */
        int tmp = new_vreg(mf, is_float_mt(from_mt) ? REG_XMM : REG_GPR);
        emit_mov(mf, m_vreg(tmp), a, mt_size(from_mt), loc);
        a = m_vreg(tmp);
    }
    MOperand dst = m_vreg(in->dst);
    unsigned from = mt_size(from_mt);
    unsigned to = mt_size(in->ty);
    bool from_xmm = is_float_mt(from_mt);
    bool to_xmm = is_float_mt(in->ty);

    switch (in->conv) {
    case CV_TRUNC:
        emit_mov(mf, dst, a, to, loc);
        break;
    case CV_SEXT: {
        MInst *m = emit_at(mf, M_MOVSX, from, loc);
        m->dst = dst;
        m->a = a;
        m->b = m_imm(to);
        break;
    }
    case CV_ZEXT:
        if (from == 4 && to == 8) {
            emit_mov(mf, dst, a, 4, loc); /* a 32-bit move zero-extends */
        } else {
            MInst *m = emit_at(mf, M_MOVZX, from, loc);
            m->dst = dst;
            m->a = a;
            m->b = m_imm(to);
        }
        break;
    case CV_TO_BOOL: {
        if (from_xmm) {
            MOperand zero = float_const(mf, 0, from);
            MInst *m = emit_at(mf, from_mt == MT_F32 ? M_UCOMISS : M_UCOMISD, from, loc);
            m->a = a;
            m->b = zero;
            m = emit_at(mf, M_SETCC, 1, loc);
            m->dst = m_reg(R10);
            m->cc = CC_NE;
            m = emit_at(mf, M_SETCC, 1, loc);
            m->dst = m_reg(R11);
            m->cc = CC_P;
            m = emit_at(mf, M_OR, 1, loc);
            m->dst = m_reg(R10);
            m->a = m_reg(R11);
            m = emit_at(mf, M_MOVZX, 1, loc);
            m->dst = dst;
            m->a = m_reg(R10);
            m->b = m_imm(4);
            break;
        }
        MInst *m = emit_at(mf, M_CMP, from, loc);
        m->a = a;
        m->b = m_imm(0);
        m = emit_at(mf, M_SETCC, 1, loc);
        m->dst = m_reg(R10);
        m->cc = CC_NE;
        m = emit_at(mf, M_MOVZX, 1, loc);
        m->dst = dst;
        m->a = m_reg(R10);
        m->b = m_imm(4);
        break;
    }
    case CV_F2SI: {
        MInst *m = emit_at(mf, from_mt == MT_F32 ? M_CVTSS2SI : M_CVTSD2SI, to, loc);
        m->dst = dst;
        m->a = a;
        break;
    }
    case CV_F2UI:
        if (to <= 4) {
            /* convert to 64 bits and keep the low half */
            MInst *m = emit_at(mf, from_mt == MT_F32 ? M_CVTSS2SI : M_CVTSD2SI, 8, loc);
            m->dst = m_reg(RAX);
            m->a = a;
            emit_mov(mf, dst, m_reg(RAX), to, loc);
        } else {
            /* x < 2^63 converts directly; otherwise subtract 2^63 and flip
               the sign bit. */
            MOperand big = float_const(mf, from_mt == MT_F32
                                                ? 0x5f000000u
                                                : 0x43e0000000000000ull,
                                       from);
            MInst *m = emit_at(mf, from_mt == MT_F32 ? M_MOVSS : M_MOVSD, from, loc);
            m->dst = m_reg(XMM2);
            m->a = a;
            m = emit_at(mf, from_mt == MT_F32 ? M_CVTSS2SI : M_CVTSD2SI, 8, loc);
            m->dst = m_reg(RAX);
            m->a = a;
            m = emit_at(mf, from_mt == MT_F32 ? M_MOVSS : M_MOVSD, from, loc);
            m->dst = m_reg(XMM0);
            m->a = a;
            m = emit_at(mf, from_mt == MT_F32 ? M_SUBSS : M_SUBSD, from, loc);
            m->dst = m_reg(XMM0);
            m->a = big;
            m = emit_at(mf, from_mt == MT_F32 ? M_CVTSS2SI : M_CVTSD2SI, 8, loc);
            m->dst = m_reg(R11);
            m->a = m_reg(XMM0);
            m = emit_at(mf, M_MOV, 8, loc);
            m->dst = m_reg(R10);
            m->a = m_imm(0x8000000000000000ull);
            m = emit_at(mf, M_XOR, 8, loc);
            m->dst = m_reg(R11);
            m->a = m_reg(R10);
            m = emit_at(mf, from_mt == MT_F32 ? M_UCOMISS : M_UCOMISD, from, loc);
            m->a = m_reg(XMM2);
            m->b = big;
            m = emit_at(mf, M_CMOV, 8, loc);
            m->dst = m_reg(RAX);
            m->a = m_reg(R11);
            m->cc = CC_AE;
            emit_mov(mf, dst, m_reg(RAX), 8, loc);
        }
        break;
    case CV_SI2F: {
        MInst *m = emit_at(mf, to_xmm && in->ty == MT_F32 ? M_CVTSI2SS : M_CVTSI2SD, from, loc);
        m->dst = dst;
        m->a = a;
        break;
    }
    case CV_UI2F:
        if (from < 8) {
            int wide = new_vreg(mf, REG_GPR);
            MInst *m = emit_at(mf, M_MOVZX, from, loc);
            m->dst = m_vreg(wide);
            m->a = a;
            m->b = m_imm(8);
            m = emit_at(mf, in->ty == MT_F32 ? M_CVTSI2SS : M_CVTSI2SD, 8, loc);
            m->dst = dst;
            m->a = m_vreg(wide);
        } else {
            /* (x >> 1) | (x & 1), converted and doubled */
            MInst *m = emit_at(mf, M_MOV, 8, loc);
            m->dst = m_reg(RAX);
            m->a = a;
            m = emit_at(mf, M_MOV, 8, loc);
            m->dst = m_reg(R10);
            m->a = m_reg(RAX);
            m = emit_at(mf, M_SHR_IMM, 8, loc);
            m->dst = m_reg(R10);
            m->a = m_imm(1);
            m = emit_at(mf, M_AND_IMM, 8, loc);
            m->dst = m_reg(RAX);
            m->a = m_imm(1);
            m = emit_at(mf, M_OR, 8, loc);
            m->dst = m_reg(R10);
            m->a = m_reg(RAX);
            m = emit_at(mf, in->ty == MT_F32 ? M_CVTSI2SS : M_CVTSI2SD, 8, loc);
            m->dst = m_reg(XMM0);
            m->a = m_reg(R10);
            m = emit_at(mf, in->ty == MT_F32 ? M_ADDSS : M_ADDSD, 8, loc);
            m->dst = m_reg(XMM0);
            m->a = m_reg(XMM0);
            m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, 8, loc);
            m->dst = dst;
            m->a = m_reg(XMM0);
        }
        break;
    case CV_FEXT: {
        MInst *m = emit_at(mf, M_CVTSS2SD, 8, loc);
        m->dst = dst;
        m->a = a;
        break;
    }
    case CV_FTRUNC: {
        MInst *m = emit_at(mf, M_CVTSD2SS, 4, loc);
        m->dst = dst;
        m->a = a;
        break;
    }
    case CV_BITCAST:
    case CV_PTR2INT:
    case CV_INT2PTR:
        if (from_xmm != to_xmm) {
            MInst *m = emit_at(mf, (from == 8 && to == 8) ? M_MOVQ : M_MOVD, to, loc);
            m->dst = dst;
            m->a = a;
        } else {
            emit_mov(mf, dst, a, to, loc);
        }
        break;
    }
}

/* ---- arithmetic ---- */

static void sel_binop(MFunc *mf, const IrInst *in, MOp op)
{
    MachineType t = int_op_type(in->ty);
    unsigned sz = mt_size(t);
    MOperand dst = m_vreg(in->dst);
    /* both operands are materialised before the operation is emitted */
    MOperand a = value_sized(mf, &in->a, t, in->flags, in->loc);
    MOperand b = imm_fits(mf, value_sized(mf, &in->b, t, in->flags, in->loc), sz, in->loc);
    emit_mov(mf, dst, a, sz, in->loc);
    MInst *m = emit_at(mf, op, sz, in->loc);
    m->dst = dst;
    m->a = b;
}

static void sel_float_binop(MFunc *mf, const IrInst *in, MOp op32, MOp op64)
{
    bool f32 = in->ty == MT_F32;
    MOperand dst = m_vreg(in->dst);
    MOperand a = value_of(mf, &in->a, in->loc);
    MOperand b = value_of(mf, &in->b, in->loc);
    MInst *m = emit_at(mf, f32 ? M_MOVSS : M_MOVSD, f32 ? 4 : 8, in->loc);
    m->dst = dst;
    m->a = a;
    m = emit_at(mf, f32 ? op32 : op64, f32 ? 4 : 8, in->loc);
    m->dst = dst;
    m->a = b;
}

static void sel_div(MFunc *mf, const IrInst *in, bool is_signed, bool is_rem)
{
    MachineType t = int_op_type(in->ty);
    unsigned sz = mt_size(t);
    SrcLoc loc = in->loc;
    emit_mov(mf, m_reg(RAX), value_sized(mf, &in->a, t, in->flags, loc), sz, loc);
    if (is_signed) {
        emit_at(mf, sz == 8 ? M_CQO : M_CDQ, sz, loc);
    } else {
        MInst *m = emit_at(mf, M_XOR_ZERO, 4, loc);
        m->dst = m_reg(RDX);
    }
    MOperand div = value_sized(mf, &in->b, t, in->flags, loc);
    if (div.kind != MOP_MEM) {
        emit_mov(mf, m_reg(R11), div, sz, loc);
        div = m_reg(R11);
    }
    MInst *m = emit_at(mf, is_signed ? M_IDIV : M_DIV, sz, loc);
    m->a = div;
    emit_mov(mf, m_vreg(in->dst), m_reg(is_rem ? RDX : RAX), sz, loc);
}

static void sel_shift(MFunc *mf, const IrInst *in, MOp op)
{
    MachineType t = int_op_type(in->ty);
    unsigned sz = mt_size(t);
    SrcLoc loc = in->loc;
    MOperand dst = m_vreg(in->dst);
    MOperand a = value_sized(mf, &in->a, t, in->flags, loc);
    MOperand count;
    if (in->b.kind == OP_IMM) {
        count = m_imm(in->b.imm);
    } else {
        emit_mov(mf, m_reg(RCX), value_sized(mf, &in->b, t, in->flags, loc), sz, loc);
        count = m_reg(RCX);
    }
    emit_mov(mf, dst, a, sz, loc);
    MInst *m = emit_at(mf, op, sz, loc);
    m->dst = dst;
    m->a = count;
}

static void sel_unop(MFunc *mf, const IrInst *in, MOp op)
{
    MachineType t = int_op_type(in->ty);
    unsigned sz = mt_size(t);
    MOperand dst = m_vreg(in->dst);
    MOperand a = value_sized(mf, &in->a, t, in->flags, in->loc);
    emit_mov(mf, dst, a, sz, in->loc);
    MInst *m = emit_at(mf, op, sz, in->loc);
    m->dst = dst;
}

static void sel_cmp(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    MachineType t = in->ty;
    unsigned sz = mt_size(t);
    MOperand a = imm_fits(mf, value_sized(mf, &in->a, t, in->flags, loc), sz, loc);
    MOperand b = imm_fits(mf, value_sized(mf, &in->b, t, in->flags, loc), sz, loc);
    if (a.kind == MOP_IMM && b.kind == MOP_IMM) {
        emit_mov(mf, m_reg(R10), a, sz, loc);
        a = m_reg(R10);
    }
    MOperand dst = m_vreg(in->dst);

    if (is_float_mt(t)) {
        bool swap = in->cmp == CMP_SLT || in->cmp == CMP_SLE;
        MInst *m = emit_at(mf, t == MT_F32 ? M_UCOMISS : M_UCOMISD, sz, loc);
        m->a = swap ? b : a;
        m->b = swap ? a : b;
        if (in->cmp == CMP_EQ || in->cmp == CMP_NE) {
            MInst *s1 = emit_at(mf, M_SETCC, 1, loc);
            s1->dst = m_reg(R10);
            s1->cc = in->cmp == CMP_EQ ? CC_E : CC_NE;
            MInst *s2 = emit_at(mf, M_SETCC, 1, loc);
            s2->dst = m_reg(R11);
            s2->cc = in->cmp == CMP_EQ ? CC_NP : CC_P;
            MInst *comb = emit_at(mf, in->cmp == CMP_EQ ? M_AND : M_OR, 1, loc);
            comb->dst = m_reg(R10);
            comb->a = m_reg(R11);
        } else {
            MInst *s1 = emit_at(mf, M_SETCC, 1, loc);
            s1->dst = m_reg(R10);
            s1->cc = (in->cmp == CMP_SLT || in->cmp == CMP_SGT) ? CC_A : CC_AE;
        }
        MInst *mv = emit_at(mf, M_MOVZX, 1, loc);
        mv->dst = dst;
        mv->a = m_reg(R10);
        mv->b = m_imm(4);
        return;
    }
    MInst *m = emit_at(mf, M_CMP, sz, loc);
    m->a = a;
    m->b = b;
    m = emit_at(mf, M_SETCC, 1, loc);
    m->dst = m_reg(R10);
    m->cc = cond_for(in->cmp);
    m = emit_at(mf, M_MOVZX, 1, loc);
    m->dst = dst;
    m->a = m_reg(R10);
    m->b = m_imm(4);
}

/* ---- calls ---- */

typedef struct ArgPlace {
    bool    in_regs;
    Reg     regs[2];
    ArgClass cls[2];
    int     nclasses;
    int64_t stack_off;
} ArgPlace;

static void sel_call(MFunc *mf, const IrInst *in)
{
    const IrCall *c = in->call;
    SrcLoc loc = in->loc;
    Vec moves;
    vec_init(&moves, mf->arena, sizeof(MovePair));

    int nint = 0, nsse = 0;
    ArgInfo ri;
    memset(&ri, 0, sizeof ri);
    if (c->ret_aggregate)
        abi_classify(c->ret_size, c->ret_align, c->ret_type, &ri);
    bool ret_mem = c->ret_aggregate && ri.memory;
    if (ret_mem)
        nint = 1; /* %rdi carries the hidden return pointer */

    size_t nargs = c->nargs;
    ArgPlace *places = (ArgPlace *)arena_alloc(mf->arena, (nargs ? nargs : 1) * sizeof(ArgPlace),
                                               8);
    int64_t stack_bytes = 0;
    for (size_t i = 0; i < nargs; i++) {
        const IrArg *arg = &c->args[i];
        ArgPlace *pl = &places[i];
        memset(pl, 0, sizeof *pl);
        ArgInfo ai;
        if (arg->is_aggregate) {
            abi_classify(arg->size, arg->align, arg->type, &ai);
        } else {
            memset(&ai, 0, sizeof ai);
            ai.size = mt_size(arg->ty);
            ai.align = ai.size;
            ai.nclasses = 1;
            ai.cls[0] = is_float_mt(arg->ty) ? CLS_SSE : CLS_INTEGER;
        }
        pl->nclasses = ai.nclasses;
        int need_int = 0, need_sse = 0;
        for (int k = 0; k < ai.nclasses; k++) {
            pl->cls[k] = ai.cls[k];
            if (ai.cls[k] == CLS_INTEGER)
                need_int++;
            else
                need_sse++;
        }
        pl->in_regs = !ai.memory && nint + need_int <= 6 && nsse + need_sse <= 8;
        if (pl->in_regs) {
            for (int k = 0; k < ai.nclasses; k++) {
                if (ai.cls[k] == CLS_INTEGER)
                    pl->regs[k] = abi_int_args[nint++];
                else
                    pl->regs[k] = abi_sse_args[nsse++];
            }
        } else {
            int64_t a = (int64_t)(ai.align > 8 ? ai.align : 8);
            stack_bytes = (stack_bytes + a - 1) & ~(a - 1);
            pl->stack_off = stack_bytes;
            stack_bytes += (int64_t)((ai.size + 7) & ~(uint64_t)7);
        }
    }
    int64_t stack_padded = (stack_bytes + 15) & ~(int64_t)15;

    if (stack_padded) {
        MInst *m = emit_at(mf, M_SUB_RSP, 8, loc);
        m->a = m_imm((uint64_t)stack_padded);
    }
    /* stack arguments */
    for (size_t i = 0; i < nargs; i++) {
        const IrArg *arg = &c->args[i];
        const ArgPlace *pl = &places[i];
        if (pl->in_regs)
            continue;
        MOperand src = operand_of(mf, &arg->op, loc);
        if (arg->is_aggregate) {
            copy_bytes(mf, m_mem(RSP, pl->stack_off), src, arg->size, loc);
        } else {
            MOperand v = value_sized(mf, &arg->op, arg->ty, 0, loc);
            MInst *m = emit_at(mf, M_MOV, mt_size(arg->ty), loc);
            m->dst = m_mem(RSP, pl->stack_off);
            m->a = v;
        }
    }
    /* register arguments: one parallel move */
    for (size_t i = 0; i < nargs; i++) {
        const IrArg *arg = &c->args[i];
        const ArgPlace *pl = &places[i];
        if (!pl->in_regs)
            continue;
        MOperand src = operand_of(mf, &arg->op, loc);
        if (arg->is_aggregate) {
            for (int k = 0; k < pl->nclasses; k++) {
                uint64_t off = (uint64_t)k * 8;
                if (off >= arg->size)
                    break;
                uint64_t remaining = arg->size - off;
                MovePair *mp = (MovePair *)vec_push(&moves);
                mp->dst = m_reg(pl->regs[k]);
                mp->size = 8;
                if (pl->cls[k] == CLS_SSE && (remaining == 4 || remaining >= 8)) {
                    int xv = new_vreg(mf, REG_XMM);
                    MInst *ld = emit_at(mf, remaining >= 8 ? M_MOVSD : M_MOVSS,
                                        remaining >= 8 ? 8 : 4, loc);
                    ld->dst = m_vreg(xv);
                    ld->a = addr_add(src, (int64_t)off);
                    mp->src = m_vreg(xv);
                } else if (pl->cls[k] == CLS_SSE) {
                    MOperand g = load_eightbyte(mf, addr_add(src, (int64_t)off), remaining,
                                                loc);
                    int xv = new_vreg(mf, REG_XMM);
                    MInst *mv = emit_at(mf, M_MOVQ, 8, loc);
                    mv->dst = m_vreg(xv);
                    mv->a = g;
                    mp->src = m_vreg(xv);
                } else {
                    mp->src = load_eightbyte(mf, addr_add(src, (int64_t)off), remaining, loc);
                }
            }
        } else {
            MovePair *mp = (MovePair *)vec_push(&moves);
            mp->src = value_sized(mf, &arg->op, arg->ty, 0, loc);
            mp->dst = m_reg(pl->regs[0]);
            mp->size = 8;
        }
    }
    if (!c->sym) {
        /* the callee address has to survive the argument moves, so it is
           loaded into %r11 before them */
        emit_mov(mf, m_reg(R11), value_of(mf, &c->callee, loc), 8, loc);
    }
    if (vec_len(&moves) > 0) {
        MInst *m = emit_at(mf, M_PARMOV, 0, loc);
        m->moves = (Vec *)arena_alloc(mf->arena, sizeof(Vec), 8);
        *m->moves = moves;
    }
    if (ret_mem) {
        /* the address of the buffer the callee writes its result into */
        IrAddr ra;
        memset(&ra, 0, sizeof ra);
        ra.kind = ADDR_SLOT;
        ra.base = c->ret_slot;
        ra.index = -1;
        ra.scale = 1;
        MInst *m = emit_at(mf, M_LEA, 8, loc);
        m->dst = m_reg(RDI);
        m->a = addr_of(mf, &ra, loc);
    }
    if (c->variadic) {
        MInst *m = emit_at(mf, M_MOV, 4, loc);
        m->dst = m_reg(RAX);
        m->a = m_imm((uint64_t)nsse);
    }
    if (c->sym) {
        MInst *m = emit_at(mf, M_CALL, 0, loc);
        m->sym = c->sym;
        m->is_call = true;
    } else {
        MInst *m = emit_at(mf, M_CALL_IND, 0, loc);
        m->a = m_reg(R11);
        m->is_call = true;
    }
    if (stack_padded) {
        MInst *m = emit_at(mf, M_ADD_RSP, 8, loc);
        m->a = m_imm((uint64_t)stack_padded);
    }
    /* the result */
    if (c->ret_aggregate) {
        if (!ret_mem) {
            IrAddr ra;
            memset(&ra, 0, sizeof ra);
            ra.kind = ADDR_SLOT;
            ra.base = c->ret_slot;
            ra.index = -1;
            ra.scale = 1;
            MOperand dst = addr_of(mf, &ra, loc);
            int nint_r = 0, nsse_r = 0;
            for (int k = 0; k < ri.nclasses; k++) {
                uint64_t off = (uint64_t)k * 8;
                if (off >= c->ret_size)
                    break;
                /* one class covers at most one eightbyte */
                uint64_t remaining = c->ret_size - off;
                if (remaining > 8)
                    remaining = 8;
                if (ri.cls[k] == CLS_INTEGER) {
                    Reg r = nint_r == 0 ? RAX : RDX;
                    nint_r++;
                    store_reg_bytes(mf, addr_add(dst, (int64_t)off), r, remaining, loc);
                } else {
                    Reg r = nsse_r == 0 ? XMM0 : XMM1;
                    nsse_r++;
                    if (remaining >= 8) {
                        MInst *m = emit_at(mf, M_MOVSD, 8, loc);
                        m->dst = addr_add(dst, (int64_t)off);
                        m->a = m_reg(r);
                    } else if (remaining >= 4) {
                        MInst *m = emit_at(mf, M_MOVSS, 4, loc);
                        m->dst = addr_add(dst, (int64_t)off);
                        m->a = m_reg(r);
                    } else {
                        /* move the low bytes through a general register */
                        MInst *m = emit_at(mf, M_MOVQ, 8, loc);
                        m->dst = m_reg(R10);
                        m->a = m_reg(r);
                        store_reg_bytes(mf, addr_add(dst, (int64_t)off), R10, remaining, loc);
                    }
                }
            }
        }
        return;
    }
    if (in->dst < 0)
        return;
    if (is_float_mt(in->ty)) {
        MInst *m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(in->ty), loc);
        m->dst = m_vreg(in->dst);
        m->a = m_reg(XMM0);
    } else {
        emit_mov(mf, m_vreg(in->dst), m_reg(RAX), mt_size(in->ty), loc);
    }
}

/* ---- memory ---- */

static void sel_memcpy(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    MOperand dst = addr_of(mf, &in->addr, loc);
    MOperand src = operand_of(mf, &in->b, loc);
    if (in->size <= 16) {
        copy_bytes(mf, dst, src, in->size, loc);
        return;
    }
    emit_mov(mf, m_reg(RDI), addr_to_reg(mf, dst, loc), 8, loc);
    emit_mov(mf, m_reg(RSI), addr_to_reg(mf, src, loc), 8, loc);
    MInst *m = emit_at(mf, M_MOV, 8, loc);
    m->dst = m_reg(RDX);
    m->a = m_imm(in->size);
    m = emit_at(mf, M_CALL, 0, loc);
    m->sym = "memcpy";
    m->is_call = true;
}

static void sel_memset(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    MOperand dst = addr_of(mf, &in->addr, loc);
    uint64_t value = in->a.kind == OP_IMM ? in->a.imm : 0;
    if (in->size <= 16) {
        fill_bytes(mf, dst, value, in->size, loc);
        return;
    }
    emit_mov(mf, m_reg(RDI), addr_to_reg(mf, dst, loc), 8, loc);
    MInst *m = emit_at(mf, M_MOV, 4, loc);
    m->dst = m_reg(RSI);
    m->a = m_imm(value & 0xff);
    m = emit_at(mf, M_MOV, 8, loc);
    m->dst = m_reg(RDX);
    m->a = m_imm(in->size);
    m = emit_at(mf, M_CALL, 0, loc);
    m->sym = "memset";
    m->is_call = true;
}

static void sel_va_start(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    MOperand ap = addr_of(mf, &in->addr, loc);
    const Frame *fr = &mf->frame;
    MInst *m = emit_at(mf, M_MOV, 4, loc);
    m->dst = addr_add(ap, 0);
    m->a = m_imm((uint64_t)fr->va_nint * 8);
    m = emit_at(mf, M_MOV, 4, loc);
    m->dst = addr_add(ap, 4);
    m->a = m_imm(48 + (uint64_t)fr->va_nsse * 16);
    m = emit_at(mf, M_LEA, 8, loc);
    m->dst = m_reg(RAX);
    m->a = m_mem(RBP, fr->va_stack_off);
    m = emit_at(mf, M_MOV, 8, loc);
    m->dst = addr_add(ap, 8);
    m->a = m_reg(RAX);
    m = emit_at(mf, M_LEA, 8, loc);
    m->dst = m_reg(RAX);
    m->a = m_mem(RBP, fr->reg_save_off);
    m = emit_at(mf, M_MOV, 8, loc);
    m->dst = addr_add(ap, 16);
    m->a = m_reg(RAX);
}

static void sel_va_arg(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    MOperand ap = addr_of(mf, &in->addr, loc);
    uint64_t size = in->size;
    unsigned align = in->align ? in->align : 8;
    bool is_float = is_float_mt(in->ty);
    bool is_agg = in->dst < 0;

    /* %rax = pointer to the argument */
    int reg_blk = new_mblock(mf);
    int mem_blk = new_mblock(mf);
    int done_blk = new_mblock(mf);
    MInst *m;

    if (!is_agg) {
        /* scalar: registers or the overflow area */
        m = emit_at(mf, M_MOV, 4, loc);
        m->dst = m_reg(RCX);
        m->a = addr_add(ap, is_float ? 4 : 0);
        m = emit_at(mf, M_CMP, 4, loc);
        m->a = m_reg(RCX);
        m->b = m_imm(is_float ? 160 : 40);
        m = emit_at(mf, M_JCC, 0, loc);
        m->cc = CC_A;
        m->label = label_of(mf, mem_blk);
        m = emit_at(mf, M_JMP, 0, loc);
        m->label = label_of(mf, reg_blk);

        mf->cur_block = reg_blk;
        m = emit_at(mf, M_MOV, 8, loc);
        m->dst = m_reg(RAX);
        m->a = addr_add(ap, 16); /* reg_save_area */
        m = emit_at(mf, M_ADD, 8, loc);
        m->dst = m_reg(RAX);
        m->a = m_reg(RCX);
        m = emit_at(mf, M_ADD_IMM, 4, loc);
        m->dst = m_reg(RCX);
        m->a = m_imm(is_float ? 16 : 8);
        m = emit_at(mf, M_MOV, 4, loc);
        m->dst = addr_add(ap, is_float ? 4 : 0);
        m->a = m_reg(RCX);
        m = emit_at(mf, M_JMP, 0, loc);
        m->label = label_of(mf, done_blk);

        mf->cur_block = mem_blk;
        m = emit_at(mf, M_MOV, 8, loc);
        m->dst = m_reg(RAX);
        m->a = addr_add(ap, 8); /* overflow_arg_area */
        m = emit_at(mf, M_LEA, 8, loc);
        m->dst = m_reg(RDX);
        m->a = m_mem(RAX, 8);
        m = emit_at(mf, M_MOV, 8, loc);
        m->dst = addr_add(ap, 8);
        m->a = m_reg(RDX);
        m = emit_at(mf, M_JMP, 0, loc);
        m->label = label_of(mf, done_blk);

        mf->cur_block = done_blk;
        MOperand val = m_mem(RAX, 0);
        if (is_float) {
            m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(in->ty), loc);
            m->dst = m_vreg(in->dst);
            m->a = val;
        } else if (mt_size(in->ty) < 4) {
            m = emit_at(mf, M_MOVZX, mt_size(in->ty), loc);
            m->dst = m_vreg(in->dst);
            m->a = val;
            m->b = m_imm(4);
        } else {
            emit_mov(mf, m_vreg(in->dst), val, mt_size(in->ty), loc);
        }
        return;
    }

    /* aggregate: always from the overflow area, aligned */
    m = emit_at(mf, M_MOV, 8, loc);
    m->dst = m_reg(RAX);
    m->a = addr_add(ap, 8);
    if (align > 8) {
        m = emit_at(mf, M_ADD_IMM, 8, loc);
        m->dst = m_reg(RAX);
        m->a = m_imm(align - 1);
        m = emit_at(mf, M_AND_IMM, 8, loc);
        m->dst = m_reg(RAX);
        m->a = m_imm(~(uint64_t)(align - 1));
    }
    m = emit_at(mf, M_LEA, 8, loc);
    m->dst = m_reg(RDX);
    m->a = m_mem(RAX, (int64_t)((size + 7) & ~(uint64_t)7));
    m = emit_at(mf, M_MOV, 8, loc);
    m->dst = addr_add(ap, 8);
    m->a = m_reg(RDX);
    /* copy into the destination slot */
    MOperand dst = operand_of(mf, &in->b, loc);
    copy_bytes(mf, dst, m_mem(RAX, 0), size, loc);
    (void)reg_blk;
    (void)mem_blk;
    (void)done_blk;
}

/* ---- switch ---- */

static int cmp_case(const void *pa, const void *pb)
{
    const IrCase *a = (const IrCase *)pa;
    const IrCase *b = (const IrCase *)pb;
    if (a->value < b->value)
        return -1;
    if (a->value > b->value)
        return 1;
    return 0;
}

static void sel_switch(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    const IrSwitch *sw = in->sw;
    unsigned sz = mt_size(sw->ty);
    MOperand v = to_reg_operand(mf, value_of(mf, &in->a, loc), sz, loc);

    IrCase *cases = (IrCase *)arena_alloc(mf->arena, (sw->ncases ? sw->ncases : 1) * sizeof(IrCase),
                                           8);
    for (size_t i = 0; i < sw->ncases; i++)
        cases[i] = sw->cases[i];
    qsort(cases, sw->ncases, sizeof(IrCase), cmp_case);

    uint64_t lo = 0, hi = 0;
    bool have = sw->ncases > 0;
    if (have) {
        lo = cases[0].value;
        hi = cases[sw->ncases - 1].value;
    }
    uint64_t span = have ? hi - lo : 0;
    bool use_table = have && sw->ncases >= 4 && span <= 10 * sw->ncases && span < 4096 &&
                     sz <= 4;

    if (use_table) {
        /* normalise and range-check, then jump through a table */
        MInst *m = emit_at(mf, M_MOV, sz, loc);
        m->dst = m_reg(RCX);
        m->a = v;
        if (lo) {
            m = emit_at(mf, M_SUB, sz, loc);
            m->dst = m_reg(RCX);
            m->a = m_imm(lo);
        }
        m = emit_at(mf, M_CMP, sz, loc);
        m->a = m_reg(RCX);
        m->b = m_imm(span);
        m = emit_at(mf, M_JCC, 0, loc);
        m->cc = CC_A;
        m->label = label_of(mf, sw->default_block);

        JumpTable *jt = (JumpTable *)vec_push(&mf->jump_tables);
        jt->label = mf->next_label++;
        vec_init(&jt->entries, mf->arena, sizeof(int));
        /* fill the gaps with the default label */
        size_t next = 0;
        for (uint64_t k = 0; k <= span; k++) {
            int target = label_of(mf, sw->default_block);
            if (next < sw->ncases && cases[next].value - lo == k)
                target = label_of(mf, cases[next++].block);
            vec_push_val(&jt->entries, int, target);
        }
        m = emit_at(mf, M_LEA, 8, loc);
        m->dst = m_reg(R11);
        m->a = m_base();
        m->a.kind = MOP_MEM;
        m->a.label = jt->label;
        m = emit_at(mf, M_MOVSX, 4, loc);
        m->dst = m_reg(RCX);
        m->a = m_base();
        m->a.kind = MOP_MEM;
        m->a.reg = R11;
        m->a.index_reg = RCX;
        m->a.scale = 4;
        m->b = m_imm(8);
        m = emit_at(mf, M_ADD, 8, loc);
        m->dst = m_reg(RCX);
        m->a = m_reg(R11);
        m = emit_at(mf, M_JMP, 0, loc);
        m->label = -2; /* indirect jump through %rcx */
        return;
    }

    /* binary search over the sorted cases */
    for (size_t i = 0; i < sw->ncases; i++) {
        MInst *m = emit_at(mf, M_CMP, sz, loc);
        m->a = v;
        m->b = m_imm(cases[i].value);
        m = emit_at(mf, M_JCC, 0, loc);
        m->cc = CC_E;
        m->label = label_of(mf, cases[i].block);
    }
    MInst *m = emit_at(mf, M_JMP, 0, loc);
    m->label = label_of(mf, sw->default_block);
}

/* ---- dispatch ---- */

static void select_inst(MFunc *mf, const IrInst *in)
{
    SrcLoc loc = in->loc;
    switch (in->op) {
    case IR_NOP:
        break;
    case IR_MOV: {
        MOperand dst = m_vreg(in->dst);
        if (in->a.kind == OP_ADDR) {
            MOperand a = addr_of(mf, &in->a.addr, loc);
            MInst *m = emit_at(mf, M_LEA, 8, loc);
            m->dst = dst;
            m->a = a;
            break;
        }
        if (is_float_mt(in->ty)) {
            MInst *m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(in->ty), loc);
            m->dst = dst;
            m->a = in->a.kind == OP_IMM ? float_const(mf, in->a.imm, mt_size(in->ty))
                                       : m_vreg(in->a.vreg);
            break;
        }
        emit_mov(mf, dst, value_sized(mf, &in->a, in->ty, in->flags, loc), mt_size(in->ty),
                 loc);
        break;
    }
    case IR_LOAD: {
        MOperand dst = m_vreg(in->dst);
        MOperand a = addr_of(mf, &in->addr, loc);
        MInst *m;
        if (in->ty == MT_F32)
            m = emit_at(mf, M_MOVSS, 4, loc);
        else if (in->ty == MT_F64)
            m = emit_at(mf, M_MOVSD, 8, loc);
        else if (mt_size(in->ty) == 1 || mt_size(in->ty) == 2) {
            m = emit_at(mf, M_MOVZX, mt_size(in->ty), loc);
            m->b = m_imm(4);
        } else
            m = emit_at(mf, M_MOV, mt_size(in->ty), loc);
        m->dst = dst;
        m->a = a;
        if (in->flags & IR_VOLATILE)
            m->op = m->op; /* volatile loads are never removed */
        break;
    }
    case IR_STORE: {
        MOperand a = addr_of(mf, &in->addr, loc);
        MOperand v = value_sized(mf, &in->a, in->ty, in->flags, loc);
        unsigned sz = mt_size(in->ty);
        if (in->ty == MT_F32 || in->ty == MT_F64) {
            MInst *m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, sz, loc);
            m->dst = a;
            m->a = v;
            break;
        }
        if (v.kind == MOP_IMM && sz == 8 && (int64_t)v.imm < INT32_MIN) {
            emit_mov(mf, m_reg(RAX), v, 8, loc);
            v = m_reg(RAX);
        }
        MInst *m = emit_at(mf, M_MOV, sz, loc);
        m->dst = a;
        m->a = v;
        break;
    }
    case IR_ADDR: {
        MOperand a = addr_of(mf, &in->addr, loc);
        MInst *m = emit_at(mf, M_LEA, 8, loc);
        m->dst = m_vreg(in->dst);
        m->a = a;
        break;
    }
    case IR_ADD:
        if (is_float_mt(in->ty))
            sel_float_binop(mf, in, M_ADDSS, M_ADDSD);
        else
            sel_binop(mf, in, M_ADD);
        break;
    case IR_SUB:
        if (is_float_mt(in->ty))
            sel_float_binop(mf, in, M_SUBSS, M_SUBSD);
        else
            sel_binop(mf, in, M_SUB);
        break;
    case IR_MUL:
        if (is_float_mt(in->ty))
            sel_float_binop(mf, in, M_MULSS, M_MULSD);
        else
            sel_binop(mf, in, M_IMUL);
        break;
    case IR_SDIV:
        if (is_float_mt(in->ty))
            sel_float_binop(mf, in, M_DIVSS, M_DIVSD);
        else
            sel_div(mf, in, true, false);
        break;
    case IR_UDIV:
        sel_div(mf, in, false, false);
        break;
    case IR_SREM:
        sel_div(mf, in, true, true);
        break;
    case IR_UREM:
        sel_div(mf, in, false, true);
        break;
    case IR_AND:
        sel_binop(mf, in, M_AND);
        break;
    case IR_OR:
        sel_binop(mf, in, M_OR);
        break;
    case IR_XOR:
        sel_binop(mf, in, M_XOR);
        break;
    case IR_SHL:
        sel_shift(mf, in, M_SHL);
        break;
    case IR_LSHR:
        sel_shift(mf, in, M_SHR);
        break;
    case IR_ASHR:
        sel_shift(mf, in, M_SAR);
        break;
    case IR_NEG:
        if (is_float_mt(in->ty)) {
            /* negate by subtracting from zero */
            MOperand dst = m_vreg(in->dst);
            MOperand av = value_of(mf, &in->a, loc);
            MOperand zero = float_const(mf, 0, mt_size(in->ty));
            MInst *m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(in->ty), loc);
            m->dst = dst;
            m->a = zero;
            m = emit_at(mf, in->ty == MT_F32 ? M_SUBSS : M_SUBSD, mt_size(in->ty), loc);
            m->dst = dst;
            m->a = av;
        } else {
            sel_unop(mf, in, M_NEG);
        }
        break;
    case IR_NOT:
        sel_unop(mf, in, M_NOT);
        break;
    case IR_CMP:
        sel_cmp(mf, in);
        break;
    case IR_CONV:
        sel_conv(mf, in);
        break;
    case IR_JMP: {
        MInst *m = emit_at(mf, M_JMP, 0, loc);
        m->label = label_of(mf, in->target);
        break;
    }
    case IR_BR: {
        MOperand a = value_of(mf, &in->a, loc);
        MachineType t = in->a.ty;
        if (is_float_mt(t)) {
            MOperand zero = float_const(mf, 0, mt_size(t));
            MInst *m = emit_at(mf, t == MT_F32 ? M_UCOMISS : M_UCOMISD, mt_size(t), loc);
            m->a = a;
            m->b = zero;
            m = emit_at(mf, M_JCC, 0, loc);
            m->cc = CC_P;
            m->label = label_of(mf, in->target);
            m = emit_at(mf, M_JCC, 0, loc);
            m->cc = CC_NE;
            m->label = label_of(mf, in->target);
        } else {
            MOperand lhs = to_reg_operand(mf, a, mt_size(t), loc);
            MInst *m = emit_at(mf, M_CMP, mt_size(t), loc);
            m->a = lhs;
            m->b = m_imm(0);
            m = emit_at(mf, M_JCC, 0, loc);
            m->cc = CC_NE;
            m->label = label_of(mf, in->target);
        }
        MInst *m = emit_at(mf, M_JMP, 0, loc);
        m->label = label_of(mf, in->target2);
        break;
    }
    case IR_SWITCH:
        sel_switch(mf, in);
        break;
    case IR_RET: {
        if (in->ty != MT_VOID) {
            MOperand a = value_sized(mf, &in->a, in->ty, in->flags, loc);
            if (is_float_mt(in->ty) && a.kind == MOP_IMM) {
                int v = new_vreg(mf, REG_XMM);
                MInst *ld = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(in->ty),
                                    loc);
                ld->dst = m_vreg(v);
                ld->a = float_const(mf, a.imm, mt_size(in->ty));
                a = m_vreg(v);
            }
            if (is_float_mt(in->ty)) {
                MInst *m = emit_at(mf, in->ty == MT_F32 ? M_MOVSS : M_MOVSD, mt_size(in->ty),
                                   loc);
                m->dst = m_reg(XMM0);
                m->a = a;
            } else {
                emit_mov(mf, m_reg(RAX), a, mt_size(in->ty), loc);
            }
        }
        if (mf->frame.ret_in_memory && mf->fn->ret_slot >= 0) {
            /* the aggregate is returned through the hidden pointer */
            uint64_t size = mf->fn->ret_size;
            int64_t base = frame_slot_offset(&mf->frame, mf->fn->ret_slot);
            MInst *m = emit_at(mf, M_MOV, 8, loc);
            m->dst = m_reg(R11);
            m->a = m_mem(RBP, mf->frame.ret_ptr_off);
            if (size <= 64) {
                /* %r10 is the scratch of copy_bytes, so the pointer is in %r11 */
                copy_bytes(mf, m_mem(R11, 0), m_mem(RBP, base), size, loc);
            } else {
                emit_mov(mf, m_reg(RDI), m_reg(R11), 8, loc);
                m = emit_at(mf, M_LEA, 8, loc);
                m->dst = m_reg(RSI);
                m->a = m_mem(RBP, base);
                m = emit_at(mf, M_MOV, 8, loc);
                m->dst = m_reg(RDX);
                m->a = m_imm(size);
                m = emit_at(mf, M_CALL, 0, loc);
                m->sym = "memcpy";
                m->is_call = true;
            }
        }
        emit_at(mf, M_RET, 0, loc);
        break;
    }
    case IR_CALL:
        sel_call(mf, in);
        break;
    case IR_ALLOCA: {
        emit_mov(mf, m_reg(RAX), value_of(mf, &in->a, loc), 8, loc);
        MInst *m = emit_at(mf, M_ADD_IMM, 8, loc);
        m->dst = m_reg(RAX);
        m->a = m_imm(15);
        m = emit_at(mf, M_AND_IMM, 8, loc);
        m->dst = m_reg(RAX);
        m->a = m_imm(~(uint64_t)15);
        m = emit_at(mf, M_SUB_RSP, 8, loc);
        m->a = m_reg(RAX);
        emit_mov(mf, m_vreg(in->dst), m_reg(RSP), 8, loc);
        break;
    }
    case IR_STACK_SAVE: {
        MOperand a = addr_of(mf, &in->addr, loc);
        MInst *m = emit_at(mf, M_MOV, 8, loc);
        m->dst = a;
        m->a = m_reg(RSP);
        break;
    }
    case IR_STACK_RESTORE: {
        MOperand a = addr_of(mf, &in->addr, loc);
        MInst *m = emit_at(mf, M_MOV, 8, loc);
        m->dst = m_reg(RSP);
        m->a = a;
        break;
    }
    case IR_MEMCPY:
        sel_memcpy(mf, in);
        break;
    case IR_MEMSET:
        sel_memset(mf, in);
        break;
    case IR_VA_START:
        sel_va_start(mf, in);
        break;
    case IR_VA_ARG:
        sel_va_arg(mf, in);
        break;
    case IR_VA_END:
    case IR_VA_COPY:
        break;
    }
}

void isel_function(MFunc *mf)
{
    const IrFunc *fn = mf->fn;
    frame_layout(fn, &mf->frame, mf->arena);

    mf->num_vregs = fn->num_vregs;
    vec_clear(&mf->vreg_class);
    vec_clear(&mf->vreg_reg);
    vec_clear(&mf->vreg_spill);
    for (size_t i = 0; i < (size_t)fn->num_vregs; i++) {
        MachineType t = vec_get(&fn->vreg_types, MachineType, i);
        vec_push_val(&mf->vreg_class, RegClass, is_float_mt(t) ? REG_XMM : REG_GPR);
        vec_push_val(&mf->vreg_reg, Reg, REG_NONE);
        vec_push_val(&mf->vreg_spill, int, -1);
    }

    vec_clear(&mf->blocks);
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        MBlock *blk = (MBlock *)vec_push(&mf->blocks);
        vec_init(&blk->insts, mf->arena, sizeof(MInst));
        blk->label = mf->next_label++;
        blk->reachable = true;
    }
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        mf->cur_block = (int)i;
        const IrBlock *ib = &vec_get(&fn->blocks, IrBlock, i);
        for (size_t k = 0; k < vec_len(&ib->insts); k++)
            select_inst(mf, &vec_get(&ib->insts, IrInst, k));
        /* fall through to the next block */
        if (!block_has_terminator(mf) && i + 1 < vec_len(&fn->blocks)) {
            MInst *m = emit_at(mf, M_JMP, 0, fn->loc);
            m->label = label_of(mf, (int)i + 1);
        }
    }
}
