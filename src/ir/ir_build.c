/* Lowering of the typed syntax tree to the intermediate representation. */
#include "ir/ir.h"

#include <string.h>

#include "parse/scope.h"

typedef struct LabelRef {
    const char *name;
    int         block;
    SrcLoc      loc;
    size_t      vla_depth; /* how many VLA scopes were open at the label */
} LabelRef;

typedef struct StaticLocal {
    Decl       *decl;
    const char *sym;
} StaticLocal;

typedef struct IrBuilder {
    Sema     *sema;
    Arena    *arena;
    Diag     *diag;
    IrModule *mod;
    IrFunc   *fn;
    int       cur_block;
    Type     *ret_type;      /* return type of the function being built */
    bool      is_main;
    Vec       break_stack;    /* int */
    Vec       continue_stack; /* int */
    Vec       labels;         /* LabelRef */
    Vec       gotos;          /* LabelRef */
    Vec       string_globals; /* const char * */
    Vec       static_locals;  /* StaticLocal */
    int       static_counter;
    Vec       vla_saves;      /* int: save slots of the open VLA scopes */
    Vec       vla_block_mark; /* size_t: vla_saves length when each block began */
    Vec       break_vla;      /* size_t: vla_saves length at each break target */
    Vec       continue_vla;   /* size_t: vla_saves length at each continue target */
} IrBuilder;

/* ---- small helpers ---- */

MachineType ir_mt_of(const Type *t)
{
    switch (t->kind) {
    case TY_VOID:
        return MT_VOID;
    case TY_BOOL:
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
        return MT_I8;
    case TY_SHORT:
    case TY_USHORT:
        return MT_I16;
    case TY_INT:
    case TY_UINT:
    case TY_ENUM:
        return MT_I32;
    case TY_LONG:
    case TY_ULONG:
    case TY_LLONG:
    case TY_ULLONG:
    case TY_PTR:
        return MT_I64;
    case TY_FLOAT:
        return MT_F32;
    case TY_DOUBLE:
    case TY_LDOUBLE:
        return MT_F64;
    default:
        return MT_I64; /* arrays, records and functions are handled by address */
    }
}

static IrOperand op_vreg(int v, MachineType ty)
{
    IrOperand o;
    memset(&o, 0, sizeof o);
    o.kind = OP_VREG;
    o.vreg = v;
    o.ty = ty;
    return o;
}

static IrOperand op_imm(uint64_t bits, MachineType ty)
{
    IrOperand o;
    memset(&o, 0, sizeof o);
    o.kind = OP_IMM;
    o.imm = bits;
    o.ty = ty;
    return o;
}

static IrOperand op_addr(IrAddr a, MachineType ty)
{
    IrOperand o;
    memset(&o, 0, sizeof o);
    o.kind = OP_ADDR;
    o.addr = a;
    o.ty = ty;
    return o;
}

static IrAddr addr_slot(int slot, int64_t disp)
{
    IrAddr a;
    memset(&a, 0, sizeof a);
    a.kind = ADDR_SLOT;
    a.base = slot;
    a.index = -1;
    a.scale = 1;
    a.disp = disp;
    return a;
}

static IrAddr addr_vreg(int vreg, int64_t disp)
{
    IrAddr a;
    memset(&a, 0, sizeof a);
    a.kind = ADDR_VREG;
    a.base = vreg;
    a.index = -1;
    a.scale = 1;
    a.disp = disp;
    return a;
}

static IrAddr addr_global(const char *sym, int64_t disp)
{
    IrAddr a;
    memset(&a, 0, sizeof a);
    a.kind = ADDR_GLOBAL;
    a.base = -1;
    a.index = -1;
    a.scale = 1;
    a.disp = disp;
    a.sym = sym;
    return a;
}

static IrAddr addr_add(IrAddr a, int64_t disp)
{
    a.disp += disp;
    return a;
}

static int new_vreg(IrBuilder *b, MachineType ty)
{
    int v = b->fn->num_vregs++;
    vec_push_val(&b->fn->vreg_types, MachineType, ty);
    return v;
}

static int new_block(IrBuilder *b)
{
    IrBlock *blk = (IrBlock *)vec_push(&b->fn->blocks);
    vec_init(&blk->insts, b->arena, sizeof(IrInst));
    blk->id = (int)vec_len(&b->fn->blocks) - 1;
    return blk->id;
}

static IrInst *emit(IrBuilder *b, IrOp op, MachineType ty, SrcLoc loc)
{
    IrBlock *blk = &vec_get(&b->fn->blocks, IrBlock, (size_t)b->cur_block);
    IrInst *in = (IrInst *)vec_push(&blk->insts);
    in->op = op;
    in->ty = ty;
    in->dst = -1;
    in->target = -1;
    in->target2 = -1;
    in->loc = loc;
    return in;
}

static bool block_terminated(IrBuilder *b)
{
    IrBlock *blk = &vec_get(&b->fn->blocks, IrBlock, (size_t)b->cur_block);
    if (vec_len(&blk->insts) == 0)
        return false;
    IrInst *last = &vec_get(&blk->insts, IrInst, vec_len(&blk->insts) - 1);
    switch (last->op) {
    case IR_JMP:
    case IR_BR:
    case IR_SWITCH:
    case IR_RET:
        return true;
    default:
        return false;
    }
}

static void emit_jmp(IrBuilder *b, int target, SrcLoc loc)
{
    IrInst *in = emit(b, IR_JMP, MT_VOID, loc);
    in->target = target;
}

static int emit_mov(IrBuilder *b, IrOperand src, MachineType ty, SrcLoc loc)
{
    int d = new_vreg(b, ty);
    IrInst *in = emit(b, IR_MOV, ty, loc);
    in->dst = d;
    in->a = src;
    return d;
}

static unsigned mt_bytes(MachineType t)
{
    switch (t) {
    case MT_I8:
        return 1;
    case MT_I16:
        return 2;
    case MT_I32:
    case MT_F32:
        return 4;
    default:
        return 8;
    }
}

/* An operand for a virtual register, converted to the given machine type with
   an explicit conversion when the register holds a different width. */
static IrOperand vreg_as(IrBuilder *b, int v, MachineType to, bool is_signed, SrcLoc loc)
{
    MachineType from = vec_get(&b->fn->vreg_types, MachineType, (size_t)v);
    if (from == to || mt_bytes(from) == mt_bytes(to))
        return op_vreg(v, to);
    int d = new_vreg(b, to);
    IrInst *in = emit(b, IR_CONV, to, loc);
    in->dst = d;
    in->a = op_vreg(v, from);
    in->conv = mt_bytes(to) < mt_bytes(from) ? CV_TRUNC : (is_signed ? CV_SEXT : CV_ZEXT);
    return op_vreg(d, to);
}

static int to_vreg(IrBuilder *b, IrOperand op, SrcLoc loc)
{
    if (op.kind == OP_VREG)
        return op.vreg;
    return emit_mov(b, op, op.ty, loc);
}

/* Marks the instruction that was just emitted as a volatile access, so that
   the optimiser never removes it. */
static void mark_volatile(IrBuilder *b)
{
    IrBlock *blk = &vec_get(&b->fn->blocks, IrBlock, (size_t)b->cur_block);
    if (vec_len(&blk->insts) == 0)
        return;
    vec_get(&blk->insts, IrInst, vec_len(&blk->insts) - 1).flags |= IR_VOLATILE;
}

static bool is_volatile_type(const Type *t)
{
    return t && (ty_quals(t) & Q_VOLATILE) != 0;
}

static int emit_load(IrBuilder *b, IrAddr a, MachineType ty, SrcLoc loc)
{
    int d = new_vreg(b, ty);
    IrInst *in = emit(b, IR_LOAD, ty, loc);
    in->dst = d;
    in->addr = a;
    return d;
}

static void emit_store(IrBuilder *b, IrAddr a, IrOperand v, MachineType ty, SrcLoc loc)
{
    IrInst *in = emit(b, IR_STORE, ty, loc);
    in->addr = a;
    in->a = v;
}

static int emit_bin(IrBuilder *b, IrOp op, MachineType ty, IrOperand a, IrOperand c,
                    SrcLoc loc)
{
    int d = new_vreg(b, ty);
    IrInst *in = emit(b, op, ty, loc);
    in->dst = d;
    in->a = a;
    in->b = c;
    return d;
}

static IrConv conv_kind(const Type *from, const Type *to)
{
    bool ff = ty_is_floating(from), tf = ty_is_floating(to);
    if (to->kind == TY_BOOL)
        return CV_TO_BOOL;
    if (ff && tf)
        return ty_size(to) > ty_size(from) ? CV_FEXT : CV_FTRUNC;
    if (ff && !tf)
        return ty_is_signed(to) ? CV_F2SI : CV_F2UI;
    if (!ff && tf)
        return ty_is_signed(from) ? CV_SI2F : CV_UI2F;
    if (ty_size(to) < ty_size(from))
        return CV_TRUNC;
    if (ty_size(to) > ty_size(from))
        return ty_is_signed(from) ? CV_SEXT : CV_ZEXT;
    return CV_BITCAST;
}

/* ---- slots ---- */

static int new_slot_t(IrBuilder *b, const char *name, uint64_t size, unsigned align,
                      bool is_param, bool is_ret, const Type *type)
{
    IrSlot *s = (IrSlot *)vec_push(&b->fn->slots);
    s->name = name;
    s->size = size ? size : 1;
    s->align = align ? align : 1;
    s->is_param = is_param;
    s->is_ret = is_ret;
    s->type = type;
    return (int)vec_len(&b->fn->slots) - 1;
}

static int new_slot(IrBuilder *b, const char *name, uint64_t size, unsigned align,
                    bool is_param, bool is_ret)
{
    return new_slot_t(b, name, size, align, is_param, is_ret, NULL);
}

static int slot_for(IrBuilder *b, Decl *d)
{
    if (d->ir_slot >= 0)
        return d->ir_slot;
    int idx;
    if (ty_is_vla(d->type))
        idx = new_slot_t(b, d->name, 8, 8, d->is_param, false, NULL); /* holds a pointer */
    else
        idx = new_slot_t(b, d->name, ty_size(d->type), ty_align(d->type), d->is_param, false,
                         d->type);
    d->ir_slot = idx;
    return idx;
}

static void build_global_named(IrBuilder *b, Decl *d, const char *name, bool force_static);

/* Block-scope objects with static storage duration live in a global with a
   unique name. The global is emitted the first time the object is named, so
   that implicit objects such as __func__ are covered too. */
static const char *static_local_sym(IrBuilder *b, Decl *d)
{
    for (size_t i = 0; i < vec_len(&b->static_locals); i++) {
        StaticLocal *sl = &vec_get(&b->static_locals, StaticLocal, i);
        if (sl->decl == d)
            return sl->sym;
    }
    StaticLocal *sl = (StaticLocal *)vec_push(&b->static_locals);
    sl->decl = d;
    sl->sym = arena_printf(b->arena, "%s.%s.%d", b->fn ? b->fn->name : "", d->name,
                           b->static_counter++);
    build_global_named(b, d, sl->sym, true);
    return sl->sym;
}

static bool is_static_local(const Decl *d)
{
    return !d->is_global && d->sc == SC_STATIC;
}

static IrAddr decl_addr(IrBuilder *b, Decl *d)
{
    if (d->is_global)
        return addr_global(d->name, 0);
    if (is_static_local(d))
        return addr_global(static_local_sym(b, d), 0);
    int slot = slot_for(b, d);
    if (ty_is_vla(d->type)) {
        int v = emit_load(b, addr_slot(slot, 0), MT_I64, d->loc);
        return addr_vreg(v, 0);
    }
    return addr_slot(slot, 0);
}

/* ---- expressions ---- */

static IrOperand lower_expr(IrBuilder *b, Expr *e);
static IrAddr lower_lvalue(IrBuilder *b, Expr *e);
static IrAddr lower_aggregate(IrBuilder *b, Expr *e);
static void lower_stmt(IrBuilder *b, Stmt *st);
static void lower_branch(IrBuilder *b, Expr *e, int tblock, int fblock);
static void lower_init(IrBuilder *b, IrAddr base, Type *type, InitPlan *plan, SrcLoc loc);

static int lower_value(IrBuilder *b, Expr *e)
{
    return to_vreg(b, lower_expr(b, e), e->loc);
}

static bool is_aggregate(const Type *t)
{
    return ty_is_record(t) || ty_is_array(t);
}

/* Loads a bit-field value. */
static int bitfield_load(IrBuilder *b, IrAddr a, Field *f, SrcLoc loc, bool is_volatile)
{
    MachineType st = ir_mt_of(f->type);
    int unit = emit_load(b, a, st, loc);
    if (is_volatile)
        mark_volatile(b);
    /* widen to 64 bits */
    IrConv cv = ty_is_signed(f->type) ? CV_SEXT : CV_ZEXT;
    int wide = unit;
    if (st != MT_I64) {
        wide = new_vreg(b, MT_I64);
        IrInst *in = emit(b, IR_CONV, MT_I64, loc);
        in->dst = wide;
        in->a = op_vreg(unit, st);
        in->conv = cv;
    }
    int left = 64 - (int)f->bit_width - (int)f->bit_off;
    int shifted = wide;
    if (left > 0)
        shifted = emit_bin(b, IR_SHL, MT_I64, op_vreg(wide, MT_I64),
                           op_imm((uint64_t)left, MT_I64), loc);
    int right = 64 - (int)f->bit_width;
    if (right == 0)
        return shifted;
    return emit_bin(b, ty_is_signed(f->type) ? IR_ASHR : IR_LSHR, MT_I64,
                    op_vreg(shifted, MT_I64), op_imm((uint64_t)right, MT_I64), loc);
}

/* Stores a value into a bit-field. */
static void bitfield_store(IrBuilder *b, IrAddr a, Field *f, int value, SrcLoc loc,
                           bool is_volatile)
{
    MachineType st = ir_mt_of(f->type);
    int unit = emit_load(b, a, st, loc);
    if (is_volatile)
        mark_volatile(b);
    int wide = unit;
    if (st != MT_I64) {
        wide = new_vreg(b, MT_I64);
        IrInst *in = emit(b, IR_CONV, MT_I64, loc);
        in->dst = wide;
        in->a = op_vreg(unit, st);
        in->conv = CV_ZEXT;
    }
    uint64_t mask = f->bit_width >= 64 ? ~(uint64_t)0
                                       : (((uint64_t)1 << f->bit_width) - 1);
    uint64_t clear = ~(mask << f->bit_off);
    int cleared = emit_bin(b, IR_AND, MT_I64, op_vreg(wide, MT_I64), op_imm(clear, MT_I64),
                           loc);
    /* widen the value to 64 bits and mask it */
    int v64 = value;
    MachineType vt = vec_get(&b->fn->vreg_types, MachineType, (size_t)value);
    if (vt != MT_I64) {
        v64 = new_vreg(b, MT_I64);
        IrInst *in = emit(b, IR_CONV, MT_I64, loc);
        in->dst = v64;
        in->a = op_vreg(value, vt);
        in->conv = ty_is_signed(f->type) ? CV_SEXT : CV_ZEXT;
    }
    int masked = emit_bin(b, IR_AND, MT_I64, op_vreg(v64, MT_I64), op_imm(mask, MT_I64), loc);
    int shifted = masked;
    if (f->bit_off)
        shifted = emit_bin(b, IR_SHL, MT_I64, op_vreg(masked, MT_I64),
                           op_imm(f->bit_off, MT_I64), loc);
    int merged = emit_bin(b, IR_OR, MT_I64, op_vreg(cleared, MT_I64),
                          op_vreg(shifted, MT_I64), loc);
    /* narrow back to the storage unit */
    int out = merged;
    if (st != MT_I64) {
        out = new_vreg(b, st);
        IrInst *in = emit(b, IR_CONV, st, loc);
        in->dst = out;
        in->a = op_vreg(merged, MT_I64);
        in->conv = CV_TRUNC;
    }
    emit_store(b, a, op_vreg(out, st), st, loc);
    if (is_volatile)
        mark_volatile(b);
}

static IrOperand lower_conv(IrBuilder *b, Expr *e, Expr *op, SrcLoc loc)
{
    IrOperand src = lower_expr(b, op);
    MachineType from = ir_mt_of(op->type);
    MachineType to = ir_mt_of(e->type);
    IrConv cv = conv_kind(op->type, e->type);
    if (cv == CV_BITCAST && from == to)
        return src;
    int s = to_vreg(b, src, loc);
    int d = new_vreg(b, to);
    IrInst *in = emit(b, IR_CONV, to, loc);
    in->dst = d;
    in->a = op_vreg(s, from);
    in->conv = cv;
    return op_vreg(d, to);
}

static IrCmp cmp_for(BinOp op, bool is_signed)
{
    switch (op) {
    case BIN_EQ:
        return CMP_EQ;
    case BIN_NE:
        return CMP_NE;
    case BIN_LT:
        return is_signed ? CMP_SLT : CMP_ULT;
    case BIN_LE:
        return is_signed ? CMP_SLE : CMP_ULE;
    case BIN_GT:
        return is_signed ? CMP_SGT : CMP_UGT;
    default:
        return is_signed ? CMP_SGE : CMP_UGE;
    }
}

static bool is_comparison(BinOp op)
{
    switch (op) {
    case BIN_EQ:
    case BIN_NE:
    case BIN_LT:
    case BIN_LE:
    case BIN_GT:
    case BIN_GE:
        return true;
    default:
        return false;
    }
}

static int lower_cmp(IrBuilder *b, Expr *e)
{
    BinOp op = e->u.bin.op;
    Expr *le = e->u.bin.lhs;
    Expr *re = e->u.bin.rhs;
    MachineType mt = ir_mt_of(le->type);
    IrOperand l = lower_expr(b, le);
    IrOperand r = lower_expr(b, re);
    int d = new_vreg(b, MT_I32);
    IrInst *in = emit(b, IR_CMP, mt, e->loc);
    in->dst = d;
    in->a = l;
    in->b = r;
    in->cmp = cmp_for(op, ty_is_signed(le->type));
    return d;
}

static int lower_logical(IrBuilder *b, Expr *e)
{
    /* a && b and a || b evaluated as a value. */
    int result = new_vreg(b, MT_I32);
    int rhs_block = new_block(b);
    int true_block = new_block(b);
    int false_block = new_block(b);
    int end_block = new_block(b);

    if (e->u.bin.op == BIN_LAND) {
        lower_branch(b, e->u.bin.lhs, rhs_block, false_block);
        b->cur_block = rhs_block;
        lower_branch(b, e->u.bin.rhs, true_block, false_block);
    } else {
        lower_branch(b, e->u.bin.lhs, true_block, rhs_block);
        b->cur_block = rhs_block;
        lower_branch(b, e->u.bin.rhs, true_block, false_block);
    }
    b->cur_block = true_block;
    IrInst *in = emit(b, IR_MOV, MT_I32, e->loc);
    in->dst = result;
    in->a = op_imm(1, MT_I32);
    emit_jmp(b, end_block, e->loc);

    b->cur_block = false_block;
    in = emit(b, IR_MOV, MT_I32, e->loc);
    in->dst = result;
    in->a = op_imm(0, MT_I32);
    emit_jmp(b, end_block, e->loc);

    b->cur_block = end_block;
    return result;
}

static IrOperand lower_call(IrBuilder *b, Expr *e)
{
    Expr *callee = e->u.call.callee;
    const char *sym = NULL;
    IrOperand callee_op;
    memset(&callee_op, 0, sizeof callee_op);
    if (callee->kind == EX_IMPLICIT && callee->u.imp.ik == IC_FUNC_DECAY &&
        callee->u.imp.operand->kind == EX_IDENT) {
        sym = callee->u.imp.operand->u.ident.decl->name;
    } else {
        callee_op = lower_expr(b, callee);
    }

    size_t nargs = e->u.call.nargs;
    IrArg *args = (IrArg *)arena_alloc(b->arena, (nargs ? nargs : 1) * sizeof(IrArg), 8);
    for (size_t i = 0; i < nargs; i++) {
        Expr *a = e->u.call.args[i];
        IrArg *arg = &args[i];
        memset(arg, 0, sizeof *arg);
        arg->type = a->type;
        if (is_aggregate(a->type)) {
            arg->is_aggregate = true;
            arg->size = ty_size(a->type);
            arg->align = ty_align(a->type);
            arg->op = op_addr(lower_aggregate(b, a), MT_I64);
        } else {
            arg->ty = ir_mt_of(a->type);
            arg->op = lower_expr(b, a);
        }
    }

    Type *ft = callee->type->base; /* the function type */
    IrCall *call = (IrCall *)arena_alloc(b->arena, sizeof(IrCall), 8);
    call->sym = sym;
    call->callee = callee_op;
    call->args = args;
    call->nargs = nargs;
    call->variadic = (ft->fn_flags & FN_VARIADIC) != 0;
    call->ret_slot = -1;
    call->ret_type = e->type;

    Type *rt = e->type;
    IrInst *in = emit(b, IR_CALL, ir_mt_of(rt), e->loc);
    in->call = call;
    if (ty_is_record(rt)) {
        int slot = new_slot(b, "call.ret", ty_size(rt), ty_align(rt), false, false);
        call->ret_aggregate = true;
        call->ret_slot = slot;
        call->ret_size = ty_size(rt);
        call->ret_align = ty_align(rt);
        return op_addr(addr_slot(slot, 0), MT_I64);
    }
    if (ir_mt_of(rt) == MT_VOID)
        return op_imm(0, MT_VOID);
    int d = new_vreg(b, ir_mt_of(rt));
    in->dst = d;
    return op_vreg(d, ir_mt_of(rt));
}

static IrOperand lower_binary(IrBuilder *b, Expr *e)
{
    BinOp op = e->u.bin.op;
    if (op == BIN_LAND || op == BIN_LOR)
        return op_vreg(lower_logical(b, e), MT_I32);
    if (is_comparison(op))
        return op_vreg(lower_cmp(b, e), MT_I32);

    Expr *le = e->u.bin.lhs;
    Expr *re = e->u.bin.rhs;
    MachineType mt = ir_mt_of(e->type);

    /* pointer arithmetic */
    if (ty_is_pointer(e->type)) {
        IrOperand p = lower_expr(b, le);
        IrOperand i = lower_expr(b, re);
        if (!ty_is_pointer(le->type)) {
            IrOperand tmp = p;
            p = i;
            i = tmp;
        }
        int pv = to_vreg(b, p, e->loc);
        int iv = to_vreg(b, i, e->loc);
        Expr *size = sema_size_expr(b->sema, e->type->base, e->loc);
        int sv = lower_value(b, size);
        IrOperand p64 = vreg_as(b, pv, MT_I64, true, e->loc);
        IrOperand i64 = vreg_as(b, iv, MT_I64, true, e->loc);
        IrOperand s64 = vreg_as(b, sv, MT_I64, true, e->loc);
        int scaled = emit_bin(b, IR_MUL, MT_I64, i64, s64, e->loc);
        int d = emit_bin(b, op == BIN_ADD ? IR_ADD : IR_SUB, MT_I64, p64,
                         op_vreg(scaled, MT_I64), e->loc);
        return op_vreg(d, MT_I64);
    }
    if (op == BIN_SUB && ty_is_pointer(le->type) && ty_is_pointer(re->type)) {
        IrOperand l = lower_expr(b, le);
        IrOperand r = lower_expr(b, re);
        int lv = to_vreg(b, l, e->loc);
        int rv = to_vreg(b, r, e->loc);
        int diff = emit_bin(b, IR_SUB, MT_I64, vreg_as(b, lv, MT_I64, true, e->loc),
                            vreg_as(b, rv, MT_I64, true, e->loc), e->loc);
        Expr *size = sema_size_expr(b->sema, le->type->base, e->loc);
        int sv = lower_value(b, size);
        int d = emit_bin(b, IR_SDIV, MT_I64, op_vreg(diff, MT_I64),
                         vreg_as(b, sv, MT_I64, true, e->loc), e->loc);
        return op_vreg(d, MT_I64);
    }

    IrOperand l = lower_expr(b, le);
    IrOperand r = lower_expr(b, re);
    bool uns = !ty_is_signed(e->type);
    IrOp irop;
    switch (op) {
    case BIN_ADD:
        irop = IR_ADD;
        break;
    case BIN_SUB:
        irop = IR_SUB;
        break;
    case BIN_MUL:
        irop = IR_MUL;
        break;
    case BIN_DIV:
        irop = uns ? IR_UDIV : IR_SDIV;
        break;
    case BIN_MOD:
        irop = uns ? IR_UREM : IR_SREM;
        break;
    case BIN_AND:
        irop = IR_AND;
        break;
    case BIN_OR:
        irop = IR_OR;
        break;
    case BIN_XOR:
        irop = IR_XOR;
        break;
    case BIN_SHL:
        irop = IR_SHL;
        break;
    case BIN_SHR:
        irop = uns ? IR_LSHR : IR_ASHR;
        break;
    default:
        irop = IR_ADD;
        break;
    }
    int d = emit_bin(b, irop, mt, l, r, e->loc);
    return op_vreg(d, mt);
}

static IrOperand lower_assign(IrBuilder *b, Expr *e)
{
    Expr *lhs = e->u.assign.lhs;
    Expr *rhs = e->u.assign.rhs;
    AssignOp aop = e->u.assign.op;

    /* aggregate assignment: copy */
    if (is_aggregate(lhs->type)) {
        IrAddr dst = lower_lvalue(b, lhs);
        IrAddr src = lower_aggregate(b, rhs);
        IrInst *in = emit(b, IR_MEMCPY, MT_VOID, e->loc);
        in->addr = dst;
        in->b = op_addr(src, MT_I64);
        in->size = ty_size(lhs->type);
        return op_addr(dst, MT_I64);
    }

    IrAddr addr = lower_lvalue(b, lhs);
    bool bitfield = lhs->kind == EX_MEMBER && lhs->u.member.field &&
                    lhs->u.member.field->is_bitfield;
    MachineType mt = ir_mt_of(lhs->type);
    bool vol = is_volatile_type(lhs->type) ||
               (lhs->kind == EX_MEMBER && lhs->u.member.base &&
                is_volatile_type(lhs->u.member.base->type));

    if (aop == ASG_ASSIGN) {
        IrOperand v = lower_expr(b, rhs);
        if (bitfield) {
            bitfield_store(b, addr, lhs->u.member.field, to_vreg(b, v, e->loc), e->loc, vol);
            return v;
        }
        emit_store(b, addr, v, mt, e->loc);
        if (vol)
            mark_volatile(b);
        return v;
    }

    /* compound assignment: load, operate, store */
    int cur;
    if (bitfield) {
        cur = bitfield_load(b, addr, lhs->u.member.field, e->loc, vol);
    } else {
        cur = emit_load(b, addr, mt, e->loc);
        if (vol)
            mark_volatile(b);
    }
    IrOperand rv = lower_expr(b, rhs);
    BinOp op;
    switch (aop) {
    case ASG_ADD:
        op = BIN_ADD;
        break;
    case ASG_SUB:
        op = BIN_SUB;
        break;
    case ASG_MUL:
        op = BIN_MUL;
        break;
    case ASG_DIV:
        op = BIN_DIV;
        break;
    case ASG_MOD:
        op = BIN_MOD;
        break;
    case ASG_SHL:
        op = BIN_SHL;
        break;
    case ASG_SHR:
        op = BIN_SHR;
        break;
    case ASG_AND:
        op = BIN_AND;
        break;
    case ASG_XOR:
        op = BIN_XOR;
        break;
    default:
        op = BIN_OR;
        break;
    }
    int result;
    if (ty_is_pointer(lhs->type)) {
        Expr *size = sema_size_expr(b->sema, lhs->type->base, e->loc);
        int sv = lower_value(b, size);
        int iv = to_vreg(b, rv, e->loc);
        int scaled = emit_bin(b, IR_MUL, MT_I64, vreg_as(b, iv, MT_I64, true, e->loc),
                              vreg_as(b, sv, MT_I64, true, e->loc), e->loc);
        result = emit_bin(b, op == BIN_ADD ? IR_ADD : IR_SUB, MT_I64,
                          vreg_as(b, cur, MT_I64, true, e->loc), op_vreg(scaled, MT_I64),
                          e->loc);
    } else {
        bool uns = !ty_is_signed(lhs->type);
        IrOp irop;
        switch (op) {
        case BIN_ADD:
            irop = IR_ADD;
            break;
        case BIN_SUB:
            irop = IR_SUB;
            break;
        case BIN_MUL:
            irop = IR_MUL;
            break;
        case BIN_DIV:
            irop = uns ? IR_UDIV : IR_SDIV;
            break;
        case BIN_MOD:
            irop = uns ? IR_UREM : IR_SREM;
            break;
        case BIN_SHL:
            irop = IR_SHL;
            break;
        case BIN_SHR:
            irop = uns ? IR_LSHR : IR_ASHR;
            break;
        case BIN_AND:
            irop = IR_AND;
            break;
        case BIN_XOR:
            irop = IR_XOR;
            break;
        default:
            irop = IR_OR;
            break;
        }
        /* the operation is performed in the promoted type */
        MachineType opt = mt;
        if (mt == MT_I8 || mt == MT_I16)
            opt = MT_I32;
        IrOperand lo = op_vreg(cur, mt);
        if (opt != mt) {
            int wide = new_vreg(b, opt);
            IrInst *in = emit(b, IR_CONV, opt, e->loc);
            in->dst = wide;
            in->a = lo;
            in->conv = ty_is_signed(lhs->type) ? CV_SEXT : CV_ZEXT;
            lo = op_vreg(wide, opt);
        }
        int r = emit_bin(b, irop, opt, lo, rv, e->loc);
        if (opt != mt) {
            int narrow = new_vreg(b, mt);
            IrInst *in = emit(b, IR_CONV, mt, e->loc);
            in->dst = narrow;
            in->a = op_vreg(r, opt);
            in->conv = CV_TRUNC;
            r = narrow;
        }
        result = r;
    }
    if (bitfield) {
        bitfield_store(b, addr, lhs->u.member.field, result, e->loc, vol);
    } else {
        emit_store(b, addr, op_vreg(result, mt), mt, e->loc);
        if (vol)
            mark_volatile(b);
    }
    return op_vreg(result, mt);
}

static IrOperand lower_incdec(IrBuilder *b, Expr *e)
{
    Expr *op = e->u.postfix.operand;
    IrAddr addr = lower_lvalue(b, op);
    bool bitfield = op->kind == EX_MEMBER && op->u.member.field &&
                    op->u.member.field->is_bitfield;
    MachineType mt = ir_mt_of(op->type);
    bool vol = is_volatile_type(op->type) ||
               (op->kind == EX_MEMBER && op->u.member.base &&
                is_volatile_type(op->u.member.base->type));
    int old;
    if (bitfield) {
        old = bitfield_load(b, addr, op->u.member.field, e->loc, vol);
    } else {
        old = emit_load(b, addr, mt, e->loc);
        if (vol)
            mark_volatile(b);
    }
    int delta;
    if (ty_is_pointer(op->type)) {
        Expr *size = sema_size_expr(b->sema, op->type->base, e->loc);
        delta = lower_value(b, size);
    } else {
        delta = emit_mov(b, op_imm(1, mt), mt, e->loc);
        if (mt == MT_I8 || mt == MT_I16) {
            /* the addition happens in the promoted type */
            int wide = new_vreg(b, MT_I32);
            IrInst *in = emit(b, IR_CONV, MT_I32, e->loc);
            in->dst = wide;
            in->a = op_vreg(old, mt);
            in->conv = ty_is_signed(op->type) ? CV_SEXT : CV_ZEXT;
            int sum = emit_bin(b, e->u.postfix.is_inc ? IR_ADD : IR_SUB, MT_I32,
                               op_vreg(wide, MT_I32), op_imm(1, MT_I32), e->loc);
            int narrow = new_vreg(b, mt);
            in = emit(b, IR_CONV, mt, e->loc);
            in->dst = narrow;
            in->a = op_vreg(sum, MT_I32);
            in->conv = CV_TRUNC;
            if (bitfield) {
                bitfield_store(b, addr, op->u.member.field, narrow, e->loc, vol);
            } else {
                emit_store(b, addr, op_vreg(narrow, mt), mt, e->loc);
                if (vol)
                    mark_volatile(b);
            }
            return op_vreg(e->u.postfix.is_prefix ? narrow : old, mt);
        }
    }
    int nv = emit_bin(b, e->u.postfix.is_inc ? IR_ADD : IR_SUB, mt, op_vreg(old, mt),
                      op_vreg(delta, mt), e->loc);
    if (bitfield) {
        bitfield_store(b, addr, op->u.member.field, nv, e->loc, vol);
    } else {
        emit_store(b, addr, op_vreg(nv, mt), mt, e->loc);
        if (vol)
            mark_volatile(b);
    }
    return op_vreg(e->u.postfix.is_prefix ? nv : old, mt);
}

static IrOperand lower_cond_expr(IrBuilder *b, Expr *e)
{
    int then_block = new_block(b);
    int else_block = new_block(b);
    int end_block = new_block(b);
    lower_branch(b, e->u.cond.cond, then_block, else_block);

    Type *rt = e->type;
    if (is_aggregate(rt)) {
        int slot = new_slot(b, "cond", ty_size(rt), ty_align(rt), false, false);
        b->cur_block = then_block;
        IrAddr ta = lower_aggregate(b, e->u.cond.then_);
        IrInst *in = emit(b, IR_MEMCPY, MT_VOID, e->loc);
        in->addr = addr_slot(slot, 0);
        in->b = op_addr(ta, MT_I64);
        in->size = ty_size(rt);
        emit_jmp(b, end_block, e->loc);
        b->cur_block = else_block;
        IrAddr fa = lower_aggregate(b, e->u.cond.else_);
        in = emit(b, IR_MEMCPY, MT_VOID, e->loc);
        in->addr = addr_slot(slot, 0);
        in->b = op_addr(fa, MT_I64);
        in->size = ty_size(rt);
        emit_jmp(b, end_block, e->loc);
        b->cur_block = end_block;
        return op_addr(addr_slot(slot, 0), MT_I64);
    }

    MachineType mt = ir_mt_of(rt);
    int result = new_vreg(b, mt);
    b->cur_block = then_block;
    IrOperand tv = lower_expr(b, e->u.cond.then_);
    IrInst *in = emit(b, IR_MOV, mt, e->loc);
    in->dst = result;
    in->a = tv;
    emit_jmp(b, end_block, e->loc);
    b->cur_block = else_block;
    IrOperand fv = lower_expr(b, e->u.cond.else_);
    in = emit(b, IR_MOV, mt, e->loc);
    in->dst = result;
    in->a = fv;
    emit_jmp(b, end_block, e->loc);
    b->cur_block = end_block;
    return op_vreg(result, mt);
}

static IrOperand lower_builtin(IrBuilder *b, Expr *e)
{
    switch (e->u.builtin.kind) {
    case BUILTIN_VA_START: {
        IrAddr ap = lower_aggregate(b, e->u.builtin.ap);
        IrInst *in = emit(b, IR_VA_START, MT_VOID, e->loc);
        in->addr = ap;
        return op_imm(0, MT_VOID);
    }
    case BUILTIN_VA_END:
        lower_expr(b, e->u.builtin.ap);
        return op_imm(0, MT_VOID);
    case BUILTIN_VA_COPY: {
        IrAddr dst = lower_aggregate(b, e->u.builtin.ap);
        IrAddr src = lower_aggregate(b, e->u.builtin.src);
        IrInst *in = emit(b, IR_MEMCPY, MT_VOID, e->loc);
        in->addr = dst;
        in->b = op_addr(src, MT_I64);
        in->size = 24;
        return op_imm(0, MT_VOID);
    }
    case BUILTIN_VA_ARG: {
        IrAddr ap = lower_aggregate(b, e->u.builtin.ap);
        Type *t = e->u.builtin.arg_type;
        if (is_aggregate(t)) {
            int slot = new_slot(b, "vaarg", ty_size(t), ty_align(t), false, false);
            IrInst *in = emit(b, IR_VA_ARG, MT_VOID, e->loc);
            in->addr = ap;
            in->size = ty_size(t);
            in->align = ty_align(t);
            in->b = op_addr(addr_slot(slot, 0), MT_I64);
            return op_addr(addr_slot(slot, 0), MT_I64);
        }
        MachineType mt = ir_mt_of(t);
        int d = new_vreg(b, mt);
        IrInst *in = emit(b, IR_VA_ARG, mt, e->loc);
        in->dst = d;
        in->addr = ap;
        in->size = ty_size(t);
        in->align = ty_align(t);
        in->flags = ty_is_signed(t) ? 0 : IR_UNSIGNED;
        return op_vreg(d, mt);
    }
    default:
        /* the float builtins are constants */
        return op_imm(e->u.num.bits, ir_mt_of(e->type));
    }
}

static IrOperand lower_expr(IrBuilder *b, Expr *e)
{
    if (!e)
        return op_imm(0, MT_I32);
    if (is_aggregate(e->type) && e->kind != EX_IMPLICIT && e->kind != EX_CAST)
        return op_addr(lower_aggregate(b, e), MT_I64);

    switch (e->kind) {
    case EX_INT:
        return op_imm(e->u.num.bits, ir_mt_of(e->type));
    case EX_CHAR:
        return op_imm((uint64_t)e->u.chr.value, ir_mt_of(e->type));
    case EX_FLOAT:
        return op_imm(e->u.num.bits, ir_mt_of(e->type));
    case EX_STRING:
        return op_addr(addr_global(e->u.str.label, 0), MT_I64);
    case EX_POISON:
        return op_imm(0, MT_I32);
    case EX_IDENT: {
        Decl *d = e->u.ident.decl;
        if (d->kind == DK_ENUM_CONST)
            return op_imm((uint64_t)d->enum_value, MT_I32);
        if (ty_is_func(d->type))
            return op_addr(addr_global(d->name, 0), MT_I64);
        IrAddr a = decl_addr(b, d);
        MachineType mt = ir_mt_of(d->type);
        int v = emit_load(b, a, mt, e->loc);
        if (is_volatile_type(d->type))
            mark_volatile(b);
        return op_vreg(v, mt);
    }
    case EX_PAREN:
        return lower_expr(b, e->u.paren.inner);
    case EX_IMPLICIT:
    case EX_CAST: {
        Expr *op = e->kind == EX_CAST ? e->u.cast.operand : e->u.imp.operand;
        ImplicitKind ik = e->kind == EX_CAST ? IC_ASSIGN : e->u.imp.ik;
        if (ik == IC_ARRAY_DECAY || ik == IC_FUNC_DECAY) {
            if (ik == IC_FUNC_DECAY && op->kind == EX_IDENT)
                return op_addr(addr_global(op->u.ident.decl->name, 0), MT_I64);
            return op_addr(lower_lvalue(b, op), MT_I64);
        }
        if (ik == IC_LVALUE)
            return lower_expr(b, op);
        return lower_conv(b, e, op, e->loc);
    }
    case EX_ADDR:
        return op_addr(lower_lvalue(b, e->u.addr.operand), MT_I64);
    case EX_DEREF: {
        IrAddr a = lower_lvalue(b, e);
        if (ty_is_func(e->type))
            return op_addr(a, MT_I64);
        MachineType mt = ir_mt_of(e->type);
        int v = emit_load(b, a, mt, e->loc);
        if (is_volatile_type(e->type))
            mark_volatile(b);
        return op_vreg(v, mt);
    }
    case EX_MEMBER: {
        IrAddr a = lower_lvalue(b, e);
        Field *f = e->u.member.field;
        /* a member of a volatile object is a volatile access */
        bool vol = is_volatile_type(e->type) ||
                   (e->u.member.base && is_volatile_type(e->u.member.base->type));
        if (f && f->is_bitfield)
            return op_vreg(bitfield_load(b, a, f, e->loc, vol), ir_mt_of(f->type));
        MachineType mt = ir_mt_of(e->type);
        int v = emit_load(b, a, mt, e->loc);
        if (vol)
            mark_volatile(b);
        return op_vreg(v, mt);
    }
    case EX_BINARY:
        return lower_binary(b, e);
    case EX_ASSIGN:
        return lower_assign(b, e);
    case EX_POSTFIX:
        return lower_incdec(b, e);
    case EX_COND:
        return lower_cond_expr(b, e);
    case EX_CALL:
        return lower_call(b, e);
    case EX_COMMA:
        lower_expr(b, e->u.comma.lhs);
        return lower_expr(b, e->u.comma.rhs);
    case EX_UNARY: {
        UnOp op = e->u.un.op;
        if (op == UN_PLUS)
            return lower_expr(b, e->u.un.operand);
        IrOperand v = lower_expr(b, e->u.un.operand);
        MachineType mt = ir_mt_of(e->type);
        if (op == UN_NOT) {
            int d = new_vreg(b, MT_I32);
            IrInst *in = emit(b, IR_CMP, ir_mt_of(e->u.un.operand->type), e->loc);
            in->dst = d;
            in->a = v;
            in->b = op_imm(0, ir_mt_of(e->u.un.operand->type));
            in->cmp = CMP_EQ;
            return op_vreg(d, MT_I32);
        }
        int d = emit_bin(b, op == UN_MINUS ? IR_NEG : IR_NOT, mt, v, op_imm(0, mt), e->loc);
        return op_vreg(d, mt);
    }
    case EX_SIZEOF: {
        Type *t = e->u.szof.ty;
        if (ty_is_vla(t)) {
            Expr *sz = sema_size_expr(b->sema, t, e->loc);
            if (e->u.szof.operand)
                lower_expr(b, e->u.szof.operand);
            return lower_expr(b, sz);
        }
        return op_imm(ty_size(t), MT_I64);
    }
    case EX_COMPOUND_LIT: {
        Decl *d = e->u.clit.decl;
        IrAddr a = decl_addr(b, d);
        InitPlan *plan = (InitPlan *)d->cg;
        if (plan)
            lower_init(b, a, d->type, plan, e->loc);
        return op_addr(a, MT_I64);
    }
    case EX_BUILTIN:
        return lower_builtin(b, e);
    default:
        break;
    }
    return op_imm(0, MT_I32);
}

static IrAddr lower_lvalue(IrBuilder *b, Expr *e)
{
    switch (e->kind) {
    case EX_IDENT:
        return decl_addr(b, e->u.ident.decl);
    case EX_PAREN:
        return lower_lvalue(b, e->u.paren.inner);
    case EX_IMPLICIT:
    case EX_CAST: {
        Expr *op = e->kind == EX_CAST ? e->u.cast.operand : e->u.imp.operand;
        return lower_lvalue(b, op);
    }
    case EX_MEMBER: {
        IrAddr base;
        if (e->u.member.is_arrow) {
            int v = lower_value(b, e->u.member.base);
            base = addr_vreg(v, 0);
        } else {
            base = lower_lvalue(b, e->u.member.base);
        }
        return addr_add(base, (int64_t)e->u.member.field->offset);
    }
    case EX_DEREF: {
        int v = lower_value(b, e->u.addr.operand);
        return addr_vreg(v, 0);
    }
    case EX_COMPOUND_LIT: {
        Decl *d = e->u.clit.decl;
        IrAddr a = decl_addr(b, d);
        InitPlan *plan = (InitPlan *)d->cg;
        if (plan)
            lower_init(b, a, d->type, plan, e->loc);
        return a;
    }
    case EX_STRING:
        return addr_global(e->u.str.label, 0);
    case EX_CALL: {
        IrOperand op = lower_call(b, e);
        return op.addr;
    }
    case EX_COND: {
        IrOperand op = lower_cond_expr(b, e);
        return op.addr;
    }
    case EX_ASSIGN: {
        IrOperand op = lower_assign(b, e);
        return op.addr;
    }
    case EX_COMMA:
        lower_expr(b, e->u.comma.lhs);
        return lower_aggregate(b, e->u.comma.rhs);
    default: {
        if (is_aggregate(e->type)) {
            diag_report(b->diag, ERR_CG_UNSUPPORTED, e->loc, "this aggregate expression");
            return addr_slot(0, 0);
        }
        IrOperand op = lower_expr(b, e);
        if (op.kind == OP_ADDR)
            return op.addr;
        int v = to_vreg(b, op, e->loc);
        return addr_vreg(v, 0);
    }
    }
}

static IrAddr lower_aggregate(IrBuilder *b, Expr *e)
{
    return lower_lvalue(b, e);
}

/* ---- initializers ---- */

static void lower_init(IrBuilder *b, IrAddr base, Type *type, InitPlan *plan, SrcLoc loc)
{
    if (plan->needs_zero && ty_size(type) > 0) {
        IrInst *in = emit(b, IR_MEMSET, MT_VOID, loc);
        in->addr = base;
        in->a = op_imm(0, MT_I32);
        in->size = ty_size(type);
    }
    for (size_t i = 0; i < vec_len(&plan->writes); i++) {
        InitWrite *w = &vec_get(&plan->writes, InitWrite, i);
        IrAddr a = addr_add(base, (int64_t)w->offset);
        switch (w->kind) {
        case IW_ZERO: {
            IrInst *in = emit(b, IR_MEMSET, MT_VOID, loc);
            in->addr = a;
            in->a = op_imm(0, MT_I32);
            in->size = w->size;
            break;
        }
        case IW_STRING: {
            IrInst *in = emit(b, IR_MEMCPY, MT_VOID, loc);
            in->addr = a;
            in->b = op_addr(addr_global(w->sym, 0), MT_I64);
            in->size = w->len;
            break;
        }
        case IW_EXPR: {
            if (is_aggregate(w->type)) {
                IrAddr src = lower_aggregate(b, w->value);
                IrInst *in = emit(b, IR_MEMCPY, MT_VOID, loc);
                in->addr = a;
                in->b = op_addr(src, MT_I64);
                in->size = w->size;
            } else if (w->field && w->field->is_bitfield) {
                bitfield_store(b, a, w->field, lower_value(b, w->value), loc,
                               is_volatile_type(w->type));
            } else {
                MachineType mt = ir_mt_of(w->type);
                IrOperand v = lower_expr(b, w->value);
                emit_store(b, a, v, mt, loc);
            }
            break;
        }
        }
    }
}

/* ---- statements ---- */

static void lower_branch(IrBuilder *b, Expr *e, int tblock, int fblock)
{
    switch (e->kind) {
    case EX_PAREN:
        lower_branch(b, e->u.paren.inner, tblock, fblock);
        return;
    case EX_BINARY:
        if (e->u.bin.op == BIN_LAND) {
            int mid = new_block(b);
            lower_branch(b, e->u.bin.lhs, mid, fblock);
            b->cur_block = mid;
            lower_branch(b, e->u.bin.rhs, tblock, fblock);
            return;
        }
        if (e->u.bin.op == BIN_LOR) {
            int mid = new_block(b);
            lower_branch(b, e->u.bin.lhs, tblock, mid);
            b->cur_block = mid;
            lower_branch(b, e->u.bin.rhs, tblock, fblock);
            return;
        }
        if (is_comparison(e->u.bin.op)) {
            int v = lower_cmp(b, e);
            IrInst *in = emit(b, IR_BR, MT_VOID, e->loc);
            in->a = op_vreg(v, MT_I32);
            in->target = tblock;
            in->target2 = fblock;
            return;
        }
        break;
    case EX_UNARY:
        if (e->u.un.op == UN_NOT) {
            lower_branch(b, e->u.un.operand, fblock, tblock);
            return;
        }
        break;
    case EX_IMPLICIT:
        if (e->u.imp.ik == IC_TO_BOOL) {
            lower_branch(b, e->u.imp.operand, tblock, fblock);
            return;
        }
        break;
    default:
        break;
    }
    IrOperand v = lower_expr(b, e);
    IrInst *in = emit(b, IR_BR, MT_VOID, e->loc);
    in->a = v;
    in->target = tblock;
    in->target2 = fblock;
}

static int label_block(IrBuilder *b, const char *name, SrcLoc loc)
{
    for (size_t i = 0; i < vec_len(&b->labels); i++) {
        LabelRef *l = &vec_get(&b->labels, LabelRef, i);
        if (l->name == name)
            return l->block;
    }
    LabelRef *l = (LabelRef *)vec_push(&b->labels);
    l->name = name;
    l->block = new_block(b);
    l->loc = loc;
    l->vla_depth = vec_len(&b->vla_saves);
    return l->block;
}

/* The number of VLA scopes that were open where the label was defined. */
static size_t label_vla_depth(IrBuilder *b, const char *name)
{
    for (size_t i = 0; i < vec_len(&b->labels); i++) {
        LabelRef *l = &vec_get(&b->labels, LabelRef, i);
        if (l->name == name)
            return l->vla_depth;
    }
    return vec_len(&b->vla_saves);
}

/* Restores the stack pointer to the value saved when the scope that owns the
   slot was entered. */
static void emit_stack_restore(IrBuilder *b, int save_slot, SrcLoc loc)
{
    IrInst *in = emit(b, IR_STACK_RESTORE, MT_VOID, loc);
    in->addr = addr_slot(save_slot, 0);
}

/* A jump that leaves one or more VLA scopes has to release their storage.
   Restoring the outermost scope being left releases all of them. */
static void restore_vla_scopes(IrBuilder *b, size_t depth, SrcLoc loc)
{
    if (depth < vec_len(&b->vla_saves))
        emit_stack_restore(b, vec_get(&b->vla_saves, int, depth), loc);
}

static void lower_decl(IrBuilder *b, Decl *d)
{
    if (d->kind != DK_VAR || d->is_global)
        return;
    if (is_static_local(d)) {
        (void)static_local_sym(b, d); /* emits the global */
        return;
    }
    int slot = slot_for(b, d);
    if (ty_is_vla(d->type)) {
        /* The block that declares a VLA saves the stack pointer before its
           first allocation, so that leaving the block releases the storage. */
        size_t mark = vec_len(&b->vla_block_mark)
                          ? vec_get(&b->vla_block_mark, size_t,
                                    vec_len(&b->vla_block_mark) - 1)
                          : 0;
        if (vec_len(&b->vla_saves) == mark) {
            int save_slot = new_slot_t(b, "__stack_save", 8, 8, false, false, NULL);
            IrInst *save = emit(b, IR_STACK_SAVE, MT_VOID, d->loc);
            save->addr = addr_slot(save_slot, 0);
            vec_push_val(&b->vla_saves, int, save_slot);
        }
        Expr *size = sema_size_expr(b->sema, d->type, d->loc);
        int sv = lower_value(b, size);
        int p = new_vreg(b, MT_I64);
        IrInst *in = emit(b, IR_ALLOCA, MT_I64, d->loc);
        in->dst = p;
        in->a = op_vreg(sv, MT_I64);
        b->fn->has_alloca = true;
        emit_store(b, addr_slot(slot, 0), op_vreg(p, MT_I64), MT_I64, d->loc);
        return;
    }
    InitPlan *plan = (InitPlan *)d->cg;
    if (plan)
        lower_init(b, addr_slot(slot, 0), d->type, plan, d->loc);
}

static void lower_switch(IrBuilder *b, Stmt *st)
{
    IrOperand v = lower_expr(b, st->u.switch_.cond);
    int dispatch = new_block(b);
    int break_block = new_block(b);
    emit_jmp(b, dispatch, st->loc);

    for (CaseLabel *cl = st->u.switch_.cases; cl; cl = cl->next) {
        cl->ir_block = new_block(b);
        cl->stmt->u.case_.ir_block = cl->ir_block;
    }
    int default_block = -1;
    if (st->u.switch_.default_) {
        default_block = new_block(b);
        st->u.switch_.default_->stmt->u.default_.ir_block = default_block;
    }

    vec_push_val(&b->break_stack, int, break_block);
    vec_push_val(&b->break_vla, size_t, vec_len(&b->vla_saves));
    lower_stmt(b, st->u.switch_.body);
    vec_clear(&b->break_stack);
    vec_clear(&b->break_vla);
    if (!block_terminated(b))
        emit_jmp(b, break_block, st->loc);

    /* the dispatch block */
    b->cur_block = dispatch;
    size_t n = 0;
    for (CaseLabel *cl = st->u.switch_.cases; cl; cl = cl->next)
        n++;
    IrSwitch *sw = (IrSwitch *)arena_alloc(b->arena, sizeof(IrSwitch), 8);
    sw->cases = (IrCase *)arena_alloc(b->arena, (n ? n : 1) * sizeof(IrCase), 8);
    sw->ncases = n;
    sw->default_block = default_block >= 0 ? default_block : break_block;
    sw->ty = ir_mt_of(st->u.switch_.cond->type);
    size_t i = 0;
    for (CaseLabel *cl = st->u.switch_.cases; cl; cl = cl->next) {
        /* the value is the one sema folded for the case statement */
        sw->cases[i].value = (uint64_t)(cl->stmt ? cl->stmt->u.case_.value : 0);
        sw->cases[i].block = cl->ir_block;
        i++;
    }
    IrInst *in = emit(b, IR_SWITCH, MT_VOID, st->loc);
    in->a = v;
    in->sw = sw;

    b->cur_block = break_block;
}

static void lower_stmt(IrBuilder *b, Stmt *st)
{
    if (!st)
        return;
    switch (st->kind) {
    case ST_COMPOUND: {
        size_t mark = vec_len(&b->vla_saves);
        vec_push_val(&b->vla_block_mark, size_t, mark);
        for (size_t i = 0; i < st->u.compound.n; i++)
            lower_stmt(b, st->u.compound.items[i]);
        vec_pop(&b->vla_block_mark);
        if (vec_len(&b->vla_saves) > mark) {
            /* falling out of the block releases its VLA storage */
            if (!block_terminated(b))
                emit_stack_restore(b, vec_get(&b->vla_saves, int, mark), st->loc);
            b->vla_saves.len = mark;
        }
        break;
    }
    case ST_EXPR:
        lower_expr(b, st->u.expr.e);
        break;
    case ST_NULL:
    case ST_POISON:
        break;
    case ST_DECL:
        for (size_t i = 0; i < st->u.decl.n; i++)
            lower_decl(b, st->u.decl.decls[i]);
        break;
    case ST_IF: {
        int then_block = new_block(b);
        int else_block = new_block(b);
        int end_block = new_block(b);
        lower_branch(b, st->u.if_.cond, then_block, else_block);
        b->cur_block = then_block;
        lower_stmt(b, st->u.if_.then_);
        if (!block_terminated(b))
            emit_jmp(b, end_block, st->loc);
        b->cur_block = else_block;
        if (st->u.if_.else_)
            lower_stmt(b, st->u.if_.else_);
        if (!block_terminated(b))
            emit_jmp(b, end_block, st->loc);
        b->cur_block = end_block;
        break;
    }
    case ST_WHILE: {
        int cond_block = new_block(b);
        int body_block = new_block(b);
        int end_block = new_block(b);
        emit_jmp(b, cond_block, st->loc);
        b->cur_block = cond_block;
        lower_branch(b, st->u.loop.cond, body_block, end_block);
        b->cur_block = body_block;
        vec_push_val(&b->break_stack, int, end_block);
        vec_push_val(&b->continue_stack, int, cond_block);
        vec_push_val(&b->break_vla, size_t, vec_len(&b->vla_saves));
        vec_push_val(&b->continue_vla, size_t, vec_len(&b->vla_saves));
        lower_stmt(b, st->u.loop.body);
        vec_pop(&b->break_stack);
        vec_pop(&b->continue_stack);
        vec_pop(&b->break_vla);
        vec_pop(&b->continue_vla);
        if (!block_terminated(b))
            emit_jmp(b, cond_block, st->loc);
        b->cur_block = end_block;
        break;
    }
    case ST_DO: {
        int body_block = new_block(b);
        int cond_block = new_block(b);
        int end_block = new_block(b);
        emit_jmp(b, body_block, st->loc);
        b->cur_block = body_block;
        vec_push_val(&b->break_stack, int, end_block);
        vec_push_val(&b->continue_stack, int, cond_block);
        vec_push_val(&b->break_vla, size_t, vec_len(&b->vla_saves));
        vec_push_val(&b->continue_vla, size_t, vec_len(&b->vla_saves));
        lower_stmt(b, st->u.loop.body);
        vec_pop(&b->break_stack);
        vec_pop(&b->continue_stack);
        vec_pop(&b->break_vla);
        vec_pop(&b->continue_vla);
        if (!block_terminated(b))
            emit_jmp(b, cond_block, st->loc);
        b->cur_block = cond_block;
        lower_branch(b, st->u.loop.cond, body_block, end_block);
        b->cur_block = end_block;
        break;
    }
    case ST_FOR: {
        int cond_block = new_block(b);
        int body_block = new_block(b);
        int step_block = new_block(b);
        int end_block = new_block(b);
        lower_stmt(b, st->u.for_.init);
        emit_jmp(b, cond_block, st->loc);
        b->cur_block = cond_block;
        if (st->u.for_.cond)
            lower_branch(b, st->u.for_.cond, body_block, end_block);
        else
            emit_jmp(b, body_block, st->loc);
        b->cur_block = body_block;
        vec_push_val(&b->break_stack, int, end_block);
        vec_push_val(&b->continue_stack, int, step_block);
        vec_push_val(&b->break_vla, size_t, vec_len(&b->vla_saves));
        vec_push_val(&b->continue_vla, size_t, vec_len(&b->vla_saves));
        lower_stmt(b, st->u.for_.body);
        vec_pop(&b->break_stack);
        vec_pop(&b->continue_stack);
        vec_pop(&b->break_vla);
        vec_pop(&b->continue_vla);
        if (!block_terminated(b))
            emit_jmp(b, step_block, st->loc);
        b->cur_block = step_block;
        if (st->u.for_.step)
            lower_expr(b, st->u.for_.step);
        emit_jmp(b, cond_block, st->loc);
        b->cur_block = end_block;
        break;
    }
    case ST_SWITCH:
        lower_switch(b, st);
        break;
    case ST_CASE: {
        int blk = st->u.case_.ir_block;
        if (blk >= 0) {
            if (!block_terminated(b))
                emit_jmp(b, blk, st->loc);
            b->cur_block = blk;
        }
        lower_stmt(b, st->u.case_.stmt);
        break;
    }
    case ST_DEFAULT: {
        int blk = st->u.default_.ir_block;
        if (blk >= 0) {
            if (!block_terminated(b))
                emit_jmp(b, blk, st->loc);
            b->cur_block = blk;
        }
        lower_stmt(b, st->u.default_.stmt);
        break;
    }
    case ST_LABEL: {
        int blk = label_block(b, st->u.label.name, st->loc);
        if (!block_terminated(b))
            emit_jmp(b, blk, st->loc);
        b->cur_block = blk;
        lower_stmt(b, st->u.label.stmt);
        break;
    }
    case ST_GOTO: {
        int blk = label_block(b, st->u.goto_.name, st->loc);
        restore_vla_scopes(b, label_vla_depth(b, st->u.goto_.name), st->loc);
        emit_jmp(b, blk, st->loc);
        b->cur_block = new_block(b); /* unreachable continuation */
        break;
    }
    case ST_BREAK: {
        if (vec_len(&b->break_stack) > 0) {
            int target = vec_last(&b->break_stack, int);
            restore_vla_scopes(b, vec_last(&b->break_vla, size_t), st->loc);
            emit_jmp(b, target, st->loc);
        }
        b->cur_block = new_block(b);
        break;
    }
    case ST_CONTINUE: {
        if (vec_len(&b->continue_stack) > 0) {
            int target = vec_last(&b->continue_stack, int);
            restore_vla_scopes(b, vec_last(&b->continue_vla, size_t), st->loc);
            emit_jmp(b, target, st->loc);
        }
        b->cur_block = new_block(b);
        break;
    }
    case ST_RETURN: {
        Expr *v = st->u.ret.value;
        if (v && is_aggregate(v->type)) {
            IrAddr src = lower_aggregate(b, v);
            IrInst *in = emit(b, IR_MEMCPY, MT_VOID, st->loc);
            in->addr = addr_slot(b->fn->ret_slot, 0);
            in->b = op_addr(src, MT_I64);
            in->size = b->fn->ret_size;
            IrInst *r = emit(b, IR_RET, MT_VOID, st->loc);
            (void)r;
        } else if (v) {
            IrOperand op = lower_expr(b, v);
            IrInst *in = emit(b, IR_RET, ir_mt_of(b->ret_type), st->loc);
            in->a = op;
        } else {
            emit(b, IR_RET, MT_VOID, st->loc);
        }
        b->cur_block = new_block(b); /* unreachable continuation */
        break;
    }
    }
}

/* ---- functions and globals ---- */

static void build_func(IrBuilder *b, Decl *d)
{
    IrFunc *fn = (IrFunc *)arena_alloc(b->arena, sizeof(IrFunc), 8);
    fn->name = d->name;
    fn->is_static = d->linkage == LK_INTERNAL;
    fn->loc = d->loc;
    vec_init(&fn->params, b->arena, sizeof(int));
    vec_init(&fn->slots, b->arena, sizeof(IrSlot));
    vec_init(&fn->blocks, b->arena, sizeof(IrBlock));
    vec_init(&fn->vreg_types, b->arena, sizeof(MachineType));
    fn->num_vregs = 0;
    fn->ret_slot = -1;
    vec_push_val(&b->mod->funcs, IrFunc *, fn);
    b->fn = fn;

    Type *ft = d->type;
    fn->is_variadic = (ft->fn_flags & FN_VARIADIC) != 0;
    Type *rt = ft->base;
    fn->ret_ty = ir_mt_of(rt);
    fn->ret_aggregate = ty_is_record(rt);
    fn->ret_type = rt;
    if (fn->ret_aggregate) {
        fn->ret_size = ty_size(rt);
        fn->ret_align = ty_align(rt);
        fn->ret_slot = new_slot_t(b, "ret", fn->ret_size, fn->ret_align, false, true, rt);
    }

    b->ret_type = rt;
    b->is_main = strcmp(d->name, "main") == 0;
    vec_clear(&b->labels);
    vec_clear(&b->gotos);
    vec_clear(&b->break_stack);
    vec_clear(&b->continue_stack);

    for (size_t i = 0; i < vec_len(&d->params); i++) {
        Decl *p = vec_get(&d->params, Decl *, i);
        int slot = slot_for(b, p);
        vec_push_val(&fn->params, int, slot);
    }

    b->cur_block = new_block(b);
    lower_stmt(b, d->body);

    /* Fall off the end of the function. */
    if (!block_terminated(b)) {
        IrInst *in = emit(b, IR_RET, fn->ret_aggregate ? MT_VOID : fn->ret_ty, d->loc);
        in->a = op_imm(0, fn->ret_aggregate ? MT_VOID : fn->ret_ty);
    }
    /* Every block must end with a terminator. */
    for (size_t i = 0; i < vec_len(&fn->blocks); i++) {
        b->cur_block = (int)i;
        if (!block_terminated(b))
            emit_jmp(b, (size_t)(i + 1) < vec_len(&fn->blocks) ? (int)i + 1 : 0, d->loc);
    }
    b->fn = NULL;
}

static void write_bytes(IrGlobal *g, uint64_t off, uint64_t value, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        size_t idx = (size_t)(off + i);
        if (idx >= vec_len(&g->bytes))
            break;
        vec_get(&g->bytes, unsigned char, idx) = (unsigned char)((value >> (8 * i)) & 0xff);
    }
}

static void build_global(IrBuilder *b, Decl *d)
{
    build_global_named(b, d, d->name, false);
}

static void build_global_named(IrBuilder *b, Decl *d, const char *name, bool force_static)
{
    if (d->kind != DK_VAR)
        return;
    if (!force_static) {
        if (!d->is_global)
            return;
        if (d->sc == SC_EXTERN && !d->init)
            return; /* a declaration only */
        if (!d->init && !d->is_tentative && d->sc != SC_STATIC)
            return;
    }

    IrGlobal *g = (IrGlobal *)arena_alloc(b->arena, sizeof(IrGlobal), 8);
    g->name = name;
    g->is_static = force_static || d->linkage == LK_INTERNAL;
    g->is_const = (ty_quals(d->type) & Q_CONST) != 0;
    g->size = ty_size(d->type);
    g->align = ty_align(d->type);
    vec_init(&g->bytes, b->arena, sizeof(unsigned char));
    vec_init(&g->relocs, b->arena, sizeof(IrReloc));

    InitPlan *plan = (InitPlan *)d->cg;
    if (!plan && d->init && d->init->kind == IK_STRING) {
        /* implicit objects such as __func__ are not planned by sema */
        for (uint64_t i = 0; i < g->size; i++)
            vec_push_val(&g->bytes, unsigned char, 0);
        for (uint32_t k = 0; k < d->init->u.str.len && k < g->size; k++)
            vec_get(&g->bytes, unsigned char, (size_t)k) =
                (unsigned char)d->init->u.str.data[k];
        vec_push_val(&b->mod->globals, IrGlobal *, g);
        return;
    }
    if (!plan || vec_len(&plan->writes) == 0) {
        g->is_bss = true;
        vec_push_val(&b->mod->globals, IrGlobal *, g);
        return;
    }
    for (uint64_t i = 0; i < g->size; i++)
        vec_push_val(&g->bytes, unsigned char, 0);

    for (size_t i = 0; i < vec_len(&plan->writes); i++) {
        InitWrite *w = &vec_get(&plan->writes, InitWrite, i);
        switch (w->kind) {
        case IW_ZERO:
            break;
        case IW_STRING:
            for (uint32_t k = 0; k < w->len && w->offset + k < g->size; k++)
                vec_get(&g->bytes, unsigned char, (size_t)(w->offset + k)) =
                    (unsigned char)w->data[k];
            break;
        case IW_EXPR: {
            if (!w->is_const) {
                diag_report(b->diag, ERR_INIT_NOT_CONST, w->value->loc);
                break;
            }
            if (w->field && w->field->is_bitfield) {
                /* OR the value into the storage unit */
                unsigned unit = (unsigned)ty_size(w->field->type);
                uint64_t cur = 0;
                for (unsigned k = 0; k < unit; k++)
                    cur |= (uint64_t)vec_get(&g->bytes, unsigned char,
                                             (size_t)(w->offset + k))
                           << (8 * k);
                uint64_t mask = w->field->bit_width >= 64
                                    ? ~(uint64_t)0
                                    : (((uint64_t)1 << w->field->bit_width) - 1);
                cur &= ~(mask << w->field->bit_off);
                cur |= (w->cv.v.i.bits & mask) << w->field->bit_off;
                write_bytes(g, w->offset, cur, unit);
                break;
            }
            if (w->cv.kind == CV_ADDR) {
                if (w->cv.v.addr.sym) {
                    IrReloc *r = (IrReloc *)vec_push(&g->relocs);
                    r->offset = w->offset;
                    r->sym = w->cv.v.addr.sym;
                    r->addend = w->cv.v.addr.off;
                } else {
                    write_bytes(g, w->offset, (uint64_t)w->cv.v.addr.off,
                                (unsigned)ty_size(w->type));
                }
                break;
            }
            if (w->cv.kind == CV_FLOAT) {
                uint64_t bits;
                if (ty_size(w->type) == 4) {
                    float fl = (float)w->cv.v.f;
                    uint32_t fb;
                    memcpy(&fb, &fl, sizeof fb);
                    bits = fb;
                } else {
                    memcpy(&bits, &w->cv.v.f, sizeof bits);
                }
                write_bytes(g, w->offset, bits, (unsigned)ty_size(w->type));
                break;
            }
            write_bytes(g, w->offset, w->cv.v.i.bits, (unsigned)ty_size(w->type));
            break;
        }
        }
    }
    vec_push_val(&b->mod->globals, IrGlobal *, g);
}

static void build_string(IrBuilder *b, Expr *e)
{
    if (!e->u.str.label)
        return;
    for (size_t i = 0; i < vec_len(&b->string_globals); i++)
        if (vec_get(&b->string_globals, const char *, i) == e->u.str.label)
            return;
    vec_push_val(&b->string_globals, const char *, e->u.str.label);

    IrGlobal *g = (IrGlobal *)arena_alloc(b->arena, sizeof(IrGlobal), 8);
    g->name = e->u.str.label;
    g->is_static = true;
    g->is_string = true;
    g->is_wide = e->u.str.wide;
    g->is_const = true;
    g->size = e->u.str.len;
    g->align = e->u.str.wide ? 4 : 1;
    vec_init(&g->bytes, b->arena, sizeof(unsigned char));
    vec_init(&g->relocs, b->arena, sizeof(IrReloc));
    for (uint32_t i = 0; i < e->u.str.len; i++)
        vec_push_val(&g->bytes, unsigned char, (unsigned char)e->u.str.data[i]);
    vec_push_val(&b->mod->globals, IrGlobal *, g);
}

IrModule *ir_build_module(Sema *sema, TranslationUnit *tu)
{
    IrModule *mod = (IrModule *)arena_alloc(sema->arena, sizeof(IrModule), 8);
    mod->arena = sema->arena;
    vec_init(&mod->funcs, sema->arena, sizeof(IrFunc *));
    vec_init(&mod->globals, sema->arena, sizeof(IrGlobal *));

    IrBuilder b;
    memset(&b, 0, sizeof b);
    b.sema = sema;
    b.arena = sema->arena;
    b.diag = sema->diag;
    b.mod = mod;
    vec_init(&b.break_stack, sema->arena, sizeof(int));
    vec_init(&b.continue_stack, sema->arena, sizeof(int));
    vec_init(&b.labels, sema->arena, sizeof(LabelRef));
    vec_init(&b.gotos, sema->arena, sizeof(LabelRef));
    vec_init(&b.string_globals, sema->arena, sizeof(const char *));
    vec_init(&b.static_locals, sema->arena, sizeof(StaticLocal));
    b.static_counter = 0;
    vec_init(&b.vla_saves, sema->arena, sizeof(int));
    vec_init(&b.vla_block_mark, sema->arena, sizeof(size_t));
    vec_init(&b.break_vla, sema->arena, sizeof(size_t));
    vec_init(&b.continue_vla, sema->arena, sizeof(size_t));

    Scope *fs = tu->file_scope;
    for (size_t i = 0; i < vec_len(&fs->decls); i++) {
        Decl *d = vec_get(&fs->decls, Decl *, i);
        if (d->kind == DK_VAR)
            build_global(&b, d);
        else if (d->kind == DK_FUNC && d->has_body && d->body)
            build_func(&b, d);
    }
    for (size_t i = 0; i < vec_len(&tu->strings); i++)
        build_string(&b, vec_get(&tu->strings, Expr *, i));
    return mod;
}
