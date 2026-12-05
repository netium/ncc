/* Register allocation: liveness, live intervals, linear scan, and rewriting
   of the machine instructions with the chosen locations. */
#include "codegen/mach.h"

#include <stdlib.h>
#include <string.h>

static const Reg gpr_alloc[] = { RSI, RDI, R8, R9, RBX, R12, R13, R14, R15 };
static const Reg xmm_alloc[] = { XMM8, XMM9, XMM10, XMM11, XMM12, XMM13, XMM14, XMM15 };

#define N_GPR_ALLOC ((int)(sizeof gpr_alloc / sizeof gpr_alloc[0]))
#define N_XMM_ALLOC ((int)(sizeof xmm_alloc / sizeof xmm_alloc[0]))

typedef struct Interval {
    int  vreg;
    int  start;
    int  end;
    Reg  reg;
    bool spilled;
    bool active;
} Interval;

static bool is_caller_saved(Reg r)
{
    return r == RSI || r == RDI || r == R8 || r == R9 || r >= XMM8;
}

static bool is_xmm_vreg(MFunc *mf, int v)
{
    return vec_get(&mf->vreg_class, RegClass, (size_t)v) == REG_XMM;
}

/* ---- instruction operand scanning ---- */

/* Instructions that read their destination before writing it. */
static bool op_reads_dst(MOp op)
{
    switch (op) {
    case M_ADD:
    case M_SUB:
    case M_IMUL:
    case M_AND:
    case M_OR:
    case M_XOR:
    case M_SHL:
    case M_SHR:
    case M_SAR:
    case M_SHR_IMM:
    case M_AND_IMM:
    case M_OR_IMM:
    case M_ADD_IMM:
    case M_XOR_IMM:
    case M_NEG:
    case M_NOT:
    case M_CMOV:
    case M_ADDSS:
    case M_ADDSD:
    case M_SUBSS:
    case M_SUBSD:
    case M_MULSS:
    case M_MULSD:
    case M_DIVSS:
    case M_DIVSD:
        return true;
    default:
        return false;
    }
}

static void scan_operand(const MOperand *op, bool is_def, Vec *uses, Vec *defs)
{
    if (op->kind == MOP_VREG) {
        if (is_def)
            vec_push_val(defs, int, op->vreg);
        else
            vec_push_val(uses, int, op->vreg);
    }
    if (op->kind == MOP_MEM) {
        if (op->vreg >= 0)
            vec_push_val(uses, int, op->vreg);
        if (op->index_vreg >= 0)
            vec_push_val(uses, int, op->index_vreg);
    }
}

static void scan_inst(const MInst *in, Vec *uses, Vec *defs)
{
    if (in->op == M_PARMOV && in->moves) {
        for (size_t i = 0; i < vec_len(in->moves); i++) {
            MovePair *mp = &vec_get(in->moves, MovePair, i);
            scan_operand(&mp->src, false, uses, defs);
            scan_operand(&mp->dst, true, uses, defs);
        }
        return;
    }
    bool writes_dst = in->op != M_CMP && in->op != M_TEST && in->op != M_UCOMISS &&
                      in->op != M_UCOMISD;
    if (writes_dst)
        scan_operand(&in->dst, true, uses, defs);
    if (!writes_dst || op_reads_dst(in->op))
        scan_operand(&in->dst, false, uses, defs);
    /* M_POP writes its operand */
    scan_operand(&in->a, in->op == M_POP, uses, defs);
    scan_operand(&in->b, false, uses, defs);
}

/* ---- liveness ---- */

typedef struct Liveness {
    Vec *use;  /* per block: vregs used before being defined */
    Vec *def;  /* per block: vregs defined */
    Vec *live_in;
    Vec *live_out;
    Vec *succs; /* per block: successor block indices */
    int  nblocks;
} Liveness;

static bool set_contains(const Vec *v, int x)
{
    for (size_t i = 0; i < vec_len(v); i++)
        if (vec_get(v, int, i) == x)
            return true;
    return false;
}

static void set_add(Vec *v, int x)
{
    if (!set_contains(v, x))
        vec_push_val(v, int, x);
}

static bool sets_equal(const Vec *a, const Vec *b)
{
    if (vec_len(a) != vec_len(b))
        return false;
    for (size_t i = 0; i < vec_len(a); i++)
        if (!set_contains(b, vec_get(a, int, i)))
            return false;
    return true;
}

static void collect_succs(MFunc *mf, Liveness *lv, const int *label_block, int nlabels)
{
    int n = lv->nblocks;
    lv->succs = (Vec *)arena_alloc(mf->arena, (size_t)(n ? n : 1) * sizeof(Vec), 8);
    for (int i = 0; i < n; i++) {
        Vec *succ = &lv->succs[i];
        vec_init(succ, mf->arena, sizeof(int));
        MBlock *blk = &vec_get(&mf->blocks, MBlock, (size_t)i);
        size_t ninst = vec_len(&blk->insts);
        bool terminated = false;
        for (size_t k = 0; k < ninst; k++) {
            const MInst *in = &vec_get(&blk->insts, MInst, k);
            bool last = k + 1 == ninst;
            if (in->op == M_JCC) {
                if (in->label >= 0 && in->label < nlabels)
                    set_add(succ, label_block[in->label]);
                if (last) {
                    terminated = true;
                    if (i + 1 < n)
                        set_add(succ, i + 1); /* fall through */
                }
            } else if (in->op == M_JMP) {
                if (in->label >= 0 && in->label < nlabels) {
                    set_add(succ, label_block[in->label]);
                } else if (in->label == -2) {
                    /* an indirect jump: every table entry is possible */
                    for (size_t j = 0; j < vec_len(&mf->jump_tables); j++) {
                        JumpTable *jt = &vec_get(&mf->jump_tables, JumpTable, j);
                        for (size_t e = 0; e < vec_len(&jt->entries); e++) {
                            int l = vec_get(&jt->entries, int, e);
                            if (l >= 0 && l < nlabels)
                                set_add(succ, label_block[l]);
                        }
                    }
                }
                if (last)
                    terminated = true;
            } else if (in->op == M_RET && last) {
                terminated = true;
            }
        }
        if (!terminated && i + 1 < n)
            set_add(succ, i + 1);
    }
}

static void compute_liveness(MFunc *mf, Liveness *lv)
{
    int n = (int)vec_len(&mf->blocks);
    lv->nblocks = n;
    lv->use = (Vec *)arena_alloc(mf->arena, (size_t)(n ? n : 1) * sizeof(Vec), 8);
    lv->def = (Vec *)arena_alloc(mf->arena, (size_t)(n ? n : 1) * sizeof(Vec), 8);
    lv->live_in = (Vec *)arena_alloc(mf->arena, (size_t)(n ? n : 1) * sizeof(Vec), 8);
    lv->live_out = (Vec *)arena_alloc(mf->arena, (size_t)(n ? n : 1) * sizeof(Vec), 8);
    for (int i = 0; i < n; i++) {
        vec_init(&lv->use[i], mf->arena, sizeof(int));
        vec_init(&lv->def[i], mf->arena, sizeof(int));
        vec_init(&lv->live_in[i], mf->arena, sizeof(int));
        vec_init(&lv->live_out[i], mf->arena, sizeof(int));
    }

    /* label -> block, for the successor computation */
    int nlabels = mf->next_label > 0 ? mf->next_label : 1;
    int *label_block = (int *)arena_alloc(mf->arena, (size_t)nlabels * sizeof(int), 8);
    for (int i = 0; i < nlabels; i++)
        label_block[i] = -1;
    for (int i = 0; i < n; i++) {
        int l = vec_get(&mf->blocks, MBlock, (size_t)i).label;
        if (l >= 0 && l < nlabels)
            label_block[l] = i;
    }
    collect_succs(mf, lv, label_block, nlabels);

    /* use and def */
    for (int i = 0; i < n; i++) {
        MBlock *blk = &vec_get(&mf->blocks, MBlock, (size_t)i);
        Vec uses, defs;
        vec_init(&uses, mf->arena, sizeof(int));
        vec_init(&defs, mf->arena, sizeof(int));
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            scan_inst(&vec_get(&blk->insts, MInst, k), &uses, &defs);
            for (size_t u = 0; u < vec_len(&uses); u++) {
                int v = vec_get(&uses, int, u);
                if (!set_contains(&lv->def[i], v))
                    set_add(&lv->use[i], v);
            }
            for (size_t d = 0; d < vec_len(&defs); d++)
                set_add(&lv->def[i], vec_get(&defs, int, d));
            vec_clear(&uses);
            vec_clear(&defs);
        }
    }

    /* iterate to a fixed point */
    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = n - 1; i >= 0; i--) {
            Vec out;
            vec_init(&out, mf->arena, sizeof(int));
            for (size_t s = 0; s < vec_len(&lv->succs[i]); s++) {
                int b = vec_get(&lv->succs[i], int, s);
                for (size_t k = 0; k < vec_len(&lv->live_in[b]); k++)
                    set_add(&out, vec_get(&lv->live_in[b], int, k));
            }
            Vec in;
            vec_init(&in, mf->arena, sizeof(int));
            for (size_t k = 0; k < vec_len(&out); k++) {
                int v = vec_get(&out, int, k);
                if (!set_contains(&lv->def[i], v))
                    set_add(&in, v);
            }
            for (size_t k = 0; k < vec_len(&lv->use[i]); k++)
                set_add(&in, vec_get(&lv->use[i], int, k));
            if (!sets_equal(&out, &lv->live_out[i]) || !sets_equal(&in, &lv->live_in[i]))
                changed = true;
            lv->live_out[i] = out;
            lv->live_in[i] = in;
        }
    }
}

/* ---- intervals ---- */

static int cmp_interval(const void *pa, const void *pb)
{
    const Interval *a = (const Interval *)pa;
    const Interval *b = (const Interval *)pb;
    if (a->start != b->start)
        return a->start < b->start ? -1 : 1;
    return a->vreg - b->vreg;
}

static int cmp_int(const void *pa, const void *pb)
{
    int a = *(const int *)pa;
    int b = *(const int *)pb;
    return a < b ? -1 : (a > b ? 1 : 0);
}

static void build_intervals(MFunc *mf, Liveness *lv, Vec *intervals, Vec *call_positions)
{
    int nvr = mf->num_vregs;
    Interval *iv = (Interval *)arena_alloc(mf->arena, (size_t)(nvr ? nvr : 1) * sizeof(Interval),
                                            8);
    for (int v = 0; v < nvr; v++) {
        iv[v].vreg = v;
        iv[v].start = INT32_MAX;
        iv[v].end = -1;
        iv[v].reg = REG_NONE;
        iv[v].spilled = false;
        iv[v].active = false;
    }
    int pos = 0;
    for (int i = 0; i < lv->nblocks; i++) {
        MBlock *blk = &vec_get(&mf->blocks, MBlock, (size_t)i);
        int block_start = pos;
        /* values live into the block are live from its start */
        for (size_t k = 0; k < vec_len(&lv->live_in[i]); k++) {
            int v = vec_get(&lv->live_in[i], int, k);
            if (v >= nvr)
                continue;
            if (block_start < iv[v].start)
                iv[v].start = block_start;
            if (block_start > iv[v].end)
                iv[v].end = block_start;
        }
        for (size_t k = 0; k < vec_len(&blk->insts); k++) {
            MInst *in = &vec_get(&blk->insts, MInst, k);
            Vec uses, defs;
            vec_init(&uses, mf->arena, sizeof(int));
            vec_init(&defs, mf->arena, sizeof(int));
            scan_inst(in, &uses, &defs);
            for (size_t u = 0; u < vec_len(&uses); u++) {
                int v = vec_get(&uses, int, u);
                if (v >= nvr)
                    continue;
                if (pos < iv[v].start)
                    iv[v].start = pos;
                if (pos > iv[v].end)
                    iv[v].end = pos;
            }
            for (size_t d = 0; d < vec_len(&defs); d++) {
                int v = vec_get(&defs, int, d);
                if (v >= nvr)
                    continue;
                if (pos + 1 < iv[v].start)
                    iv[v].start = pos + 1;
                if (pos + 1 > iv[v].end)
                    iv[v].end = pos + 1;
            }
            if (in->is_call)
                vec_push_val(call_positions, int, pos);
            pos += 2;
        }
        /* values live out of the block stay live to its end */
        for (size_t k = 0; k < vec_len(&lv->live_out[i]); k++) {
            int v = vec_get(&lv->live_out[i], int, k);
            if (v >= nvr)
                continue;
            if (pos < iv[v].start)
                iv[v].start = pos;
            if (pos > iv[v].end)
                iv[v].end = pos;
        }
    }
    for (int v = 0; v < nvr; v++) {
        if (iv[v].end < 0)
            continue; /* never referenced */
        vec_push_val(intervals, Interval, iv[v]);
    }
    qsort(intervals->data, vec_len(intervals), sizeof(Interval), cmp_interval);
    qsort(call_positions->data, vec_len(call_positions), sizeof(int), cmp_int);
}

static bool spans_call(const Vec *calls, int start, int end)
{
    for (size_t i = 0; i < vec_len(calls); i++) {
        int p = vec_get(calls, int, i);
        if (p >= start && p <= end)
            return true;
        if (p > end)
            break;
    }
    return false;
}

static void assign_registers(MFunc *mf, Vec *intervals, const Vec *calls)
{
    size_t n = vec_len(intervals);
    Interval *iv = vec_data(intervals, Interval);
    bool gpr_used[16];
    bool xmm_used[16];
    memset(gpr_used, 0, sizeof gpr_used);
    memset(xmm_used, 0, sizeof xmm_used);

    for (size_t i = 0; i < n; i++) {
        Interval *cur = &iv[i];
        bool xmm = is_xmm_vreg(mf, cur->vreg);
        bool crosses_call = spans_call(calls, cur->start, cur->end);

        /* expire the intervals that ended before this one starts */
        for (size_t k = 0; k < n; k++) {
            Interval *o = &iv[k];
            if (!o->active || o->reg == REG_NONE)
                continue;
            if (o->end < cur->start) {
                o->active = false;
                if (o->reg >= XMM0)
                    xmm_used[o->reg - XMM0] = false;
                else
                    gpr_used[o->reg] = false;
            }
        }
        /* find a free register */
        Reg chosen = REG_NONE;
        if (xmm) {
            for (int r = 0; r < N_XMM_ALLOC; r++) {
                Reg cand = xmm_alloc[r];
                if (xmm_used[cand - XMM0])
                    continue;
                if (crosses_call && is_caller_saved(cand))
                    continue;
                chosen = cand;
                break;
            }
        } else {
            for (int r = 0; r < N_GPR_ALLOC; r++) {
                Reg cand = gpr_alloc[r];
                if (gpr_used[cand])
                    continue;
                if (crosses_call && is_caller_saved(cand))
                    continue;
                chosen = cand;
                break;
            }
        }
        if (chosen == REG_NONE) {
            /* spill the active interval with the furthest end, if that helps */
            Interval *victim = NULL;
            for (size_t k = 0; k < n; k++) {
                Interval *o = &iv[k];
                if (!o->active || o->reg == REG_NONE)
                    continue;
                if (is_xmm_vreg(mf, o->vreg) != xmm)
                    continue;
                if (!victim || o->end > victim->end)
                    victim = o;
            }
            if (victim && victim->end > cur->end) {
                chosen = victim->reg;
                victim->spilled = true;
                victim->active = false;
                victim->reg = REG_NONE;
            } else {
                cur->spilled = true;
                cur->reg = REG_NONE;
                continue;
            }
        }
        cur->reg = chosen;
        cur->active = true;
        if (chosen >= XMM0)
            xmm_used[chosen - XMM0] = true;
        else
            gpr_used[chosen] = true;
    }
}

/* ---- rewriting ---- */

static int64_t spill_offset(MFunc *mf, int v)
{
    return vec_get(&mf->spill_off, int64_t, (size_t)vec_get(&mf->vreg_spill, int, (size_t)v));
}

static bool is_spilled(MFunc *mf, int v)
{
    return vec_get(&mf->vreg_spill, int, (size_t)v) >= 0;
}

static MInst make_inst(MOp op, unsigned size, MOperand dst, MOperand a, SrcLoc loc)
{
    MInst m;
    memset(&m, 0, sizeof m);
    m.op = op;
    m.size = size;
    m.dst = dst;
    m.a = a;
    m.loc = loc;
    m.label = -1;
    return m;
}

/* Scratch registers for one instruction: the fixed registers the instruction
   already uses are not available, and neither are the ones it reads
   implicitly. */
typedef struct Scratch {
    bool used[64];
    MOp  op;
} Scratch;

static void scratch_init(Scratch *sc, MOp op)
{
    memset(sc->used, 0, sizeof sc->used);
    sc->op = op;
}

static void scratch_reserve(Scratch *sc, const MOperand *op)
{
    if (op->kind == MOP_REG && op->reg < 64)
        sc->used[op->reg] = true;
    if (op->kind == MOP_MEM) {
        if (op->reg != REG_NONE && op->reg < 64)
            sc->used[op->reg] = true;
        if (op->index_reg != REG_NONE && op->index_reg < 64)
            sc->used[op->index_reg] = true;
    }
}

static Reg scratch_gpr(Scratch *sc)
{
    static const Reg order[] = { R10, R11, RCX, RDX, RAX };
    bool shift = sc->op == M_SHL || sc->op == M_SHR || sc->op == M_SAR || sc->op == M_SHR_IMM;
    bool divide = sc->op == M_IDIV || sc->op == M_DIV || sc->op == M_CQO || sc->op == M_CDQ;
    for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
        Reg r = order[i];
        if (sc->used[r])
            continue;
        if (r == RCX && shift)
            continue; /* the shift count lives in %cl */
        if ((r == RAX || r == RDX) && divide)
            continue; /* the dividend is in %rdx:%rax */
        sc->used[r] = true;
        return r;
    }
    sc->used[R10] = true;
    return R10;
}

static Reg scratch_xmm(Scratch *sc)
{
    static const Reg order[] = { XMM0, XMM1, XMM2 };
    for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
        Reg r = order[i];
        if (sc->used[r])
            continue;
        sc->used[r] = true;
        return r;
    }
    sc->used[XMM0] = true;
    return XMM0;
}

/* Replaces a virtual register with its location. Sources may become memory
   operands; otherwise they are loaded into a scratch register. */
static void resolve_use(MFunc *mf, Vec *pre, MOperand *op, bool allow_mem, unsigned size,
                        SrcLoc loc, Scratch *sc)
{
    (void)size; /* spill slots hold a whole register */
    if (op->kind != MOP_VREG)
        return;
    int v = op->vreg;
    if (!is_spilled(mf, v)) {
        *op = m_reg(vec_get(&mf->vreg_reg, Reg, (size_t)v));
        return;
    }
    MOperand mem = m_mem(RBP, spill_offset(mf, v));
    if (allow_mem) {
        *op = mem;
        return;
    }
    bool xmm = is_xmm_vreg(mf, v);
    Reg scratch = xmm ? scratch_xmm(sc) : scratch_gpr(sc);
    /* a spill slot always holds a whole register, whatever the width of the
       operation that reads it */
    MInst ld = make_inst(xmm ? M_MOVSD : M_MOV, 8, m_reg(scratch), mem, loc);
    vec_push_val(pre, MInst, ld);
    *op = m_reg(scratch);
}

/* A spilled destination is written through a scratch register. */
static void resolve_def(MFunc *mf, Vec *post, MOperand *op, unsigned size, SrcLoc loc,
                        Scratch *sc)
{
    (void)size; /* spill slots hold a whole register */
    if (op->kind != MOP_VREG)
        return;
    int v = op->vreg;
    if (!is_spilled(mf, v)) {
        *op = m_reg(vec_get(&mf->vreg_reg, Reg, (size_t)v));
        return;
    }
    bool xmm = is_xmm_vreg(mf, v);
    Reg scratch = xmm ? scratch_xmm(sc) : scratch_gpr(sc);
    *op = m_reg(scratch);
    /* the whole register is saved, so that a reload never loses bits */
    MInst st = make_inst(xmm ? M_MOVSD : M_MOV, 8, m_mem(RBP, spill_offset(mf, v)),
                         m_reg(scratch), loc);
    vec_push_val(post, MInst, st);
}

/* Resolves the base and index registers of a memory operand. A spilled base
   without an index is folded into the frame displacement. */
static void resolve_mem_operand(MFunc *mf, Vec *pre, MOperand *op, SrcLoc loc, Scratch *sc)
{
    if (op->kind != MOP_MEM)
        return;
    if (op->vreg >= 0) {
        int v = op->vreg;
        if (!is_spilled(mf, v)) {
            op->reg = vec_get(&mf->vreg_reg, Reg, (size_t)v);
        } else if (op->index_vreg < 0) {
            op->disp += spill_offset(mf, v);
            op->reg = RBP;
        } else {
            Reg r = scratch_gpr(sc);
            MInst ld = make_inst(M_MOV, 8, m_reg(r), m_mem(RBP, spill_offset(mf, v)), loc);
            vec_push_val(pre, MInst, ld);
            op->reg = r;
        }
        op->vreg = -1;
    }
    if (op->index_vreg >= 0) {
        int v = op->index_vreg;
        if (!is_spilled(mf, v)) {
            op->index_reg = vec_get(&mf->vreg_reg, Reg, (size_t)v);
        } else {
            Reg r = scratch_gpr(sc);
            MInst ld = make_inst(M_MOV, 8, m_reg(r), m_mem(RBP, spill_offset(mf, v)), loc);
            vec_push_val(pre, MInst, ld);
            op->index_reg = r;
        }
        op->index_vreg = -1;
    }
}

static bool op_allows_mem_src(MOp op)
{
    switch (op) {
    case M_MOV:
    case M_ADD:
    case M_SUB:
    case M_IMUL:
    case M_AND:
    case M_OR:
    case M_XOR:
    case M_CMP:
    case M_TEST:
    case M_IDIV:
    case M_DIV:
    case M_MOVZX:
    case M_MOVSX:
    case M_MOVSS:
    case M_MOVSD:
    case M_ADDSS:
    case M_ADDSD:
    case M_SUBSS:
    case M_SUBSD:
    case M_MULSS:
    case M_MULSD:
    case M_DIVSS:
    case M_DIVSD:
    case M_UCOMISS:
    case M_UCOMISD:
    case M_CVTSI2SS:
    case M_CVTSI2SD:
    case M_CVTSS2SI:
    case M_CVTSD2SI:
    case M_CVTSS2SD:
    case M_CVTSD2SS:
    case M_CMOV:
    case M_MOVQ:
    case M_MOVD:
        return true;
    default:
        return false;
    }
}

static bool imm_fits32(const MOperand *op, unsigned size)
{
    if (op->kind != MOP_IMM || size < 8)
        return true;
    int64_t v = (int64_t)op->imm;
    return v >= INT32_MIN && v <= INT32_MAX;
}

static void rewrite_inst(MFunc *mf, Vec *out, const MInst *in)
{
    MInst m = *in;
    Vec pre, post;
    vec_init(&pre, mf->arena, sizeof(MInst));
    vec_init(&post, mf->arena, sizeof(MInst));
    unsigned size = m.size ? m.size : 8;
    Scratch sc;
    scratch_init(&sc, m.op);
    if (m.op == M_PARMOV)
        sc.used[R11] = true; /* may hold the callee of an indirect call */

    if (m.op == M_PARMOV && m.moves) {
        Vec *moves = m.moves;
        for (size_t i = 0; i < vec_len(moves); i++) {
            MovePair *mp = &vec_get(moves, MovePair, i);
            unsigned width = mp->size ? mp->size : 8;
            resolve_use(mf, &pre, &mp->src, true, width, m.loc, &sc);
            resolve_def(mf, &post, &mp->dst, width, m.loc, &sc);
            resolve_mem_operand(mf, &pre, &mp->src, m.loc, &sc);
            resolve_mem_operand(mf, &pre, &mp->dst, m.loc, &sc);
        }
    } else {
        scratch_reserve(&sc, &m.dst);
        scratch_reserve(&sc, &m.a);
        scratch_reserve(&sc, &m.b);

        bool writes_dst = m.op != M_CMP && m.op != M_TEST && m.op != M_UCOMISS &&
                          m.op != M_UCOMISD;
        if (writes_dst)
            resolve_def(mf, &post, &m.dst, size, m.loc, &sc);
        else
            resolve_use(mf, &pre, &m.dst, false, size, m.loc, &sc);

        bool allow = op_allows_mem_src(m.op);
        resolve_use(mf, &pre, &m.a, allow, size, m.loc, &sc);
        resolve_use(mf, &pre, &m.b, allow, size, m.loc, &sc);

        resolve_mem_operand(mf, &pre, &m.dst, m.loc, &sc);
        resolve_mem_operand(mf, &pre, &m.a, m.loc, &sc);
        resolve_mem_operand(mf, &pre, &m.b, m.loc, &sc);

        /* x86 cannot encode two memory operands, nor a 64-bit immediate
           combined with a memory destination */
        if (m.a.kind == MOP_MEM && m.b.kind == MOP_MEM) {
            Reg r = scratch_gpr(&sc);
            MInst ld = make_inst(M_MOV, size, m_reg(r), m.b, m.loc);
            vec_push_val(&pre, MInst, ld);
            m.b = m_reg(r);
        }
        if (m.dst.kind == MOP_MEM && m.a.kind == MOP_MEM) {
            Reg r = scratch_gpr(&sc);
            MInst ld = make_inst(M_MOV, size, m_reg(r), m.a, m.loc);
            vec_push_val(&pre, MInst, ld);
            m.a = m_reg(r);
        }
        if (m.dst.kind == MOP_MEM && !imm_fits32(&m.a, size)) {
            Reg r = scratch_gpr(&sc);
            MInst ld = make_inst(M_MOV, 8, m_reg(r), m.a, m.loc);
            vec_push_val(&pre, MInst, ld);
            m.a = m_reg(r);
        }
    }

    for (size_t i = 0; i < vec_len(&pre); i++)
        vec_push_val(out, MInst, vec_get(&pre, MInst, i));
    vec_push_val(out, MInst, m);
    for (size_t i = 0; i < vec_len(&post); i++)
        vec_push_val(out, MInst, vec_get(&post, MInst, i));
}

void regalloc_function(MFunc *mf)
{
    Liveness lv;
    compute_liveness(mf, &lv);
    Vec intervals, calls;
    vec_init(&intervals, mf->arena, sizeof(Interval));
    vec_init(&calls, mf->arena, sizeof(int));
    build_intervals(mf, &lv, &intervals, &calls);
    assign_registers(mf, &intervals, &calls);

    /* record the assignment and allocate the spill slots */
    vec_clear(&mf->spill_off);
    for (size_t i = 0; i < vec_len(&intervals); i++) {
        Interval *iv = &vec_get(&intervals, Interval, i);
        vec_get(&mf->vreg_reg, Reg, (size_t)iv->vreg) = iv->reg;
        if (iv->spilled) {
            vec_get(&mf->vreg_spill, int, (size_t)iv->vreg) = (int)vec_len(&mf->spill_off);
            vec_push_val(&mf->spill_off, int64_t, 0);
        }
    }
    int64_t off = mf->frame.spill_base;
    for (size_t i = 0; i < vec_len(&mf->spill_off); i++) {
        off -= 8;
        off &= ~(int64_t)7;
        vec_get(&mf->spill_off, int64_t, i) = off;
    }
    mf->frame.num_spills = (int)vec_len(&mf->spill_off);
    /* frame_size counts the bytes below %rbp and must be a multiple of 16. */
    mf->frame.frame_size = (-off + 15) & ~(int64_t)15;

    /* which callee-saved registers are used? */
    vec_clear(&mf->used_callee_saved);
    for (size_t i = 0; i < vec_len(&intervals); i++) {
        Interval *iv = &vec_get(&intervals, Interval, i);
        if (iv->reg == REG_NONE || iv->reg >= XMM0)
            continue;
        if (!is_caller_saved(iv->reg)) {
            bool found = false;
            for (size_t k = 0; k < vec_len(&mf->used_callee_saved); k++)
                if (vec_get(&mf->used_callee_saved, Reg, k) == iv->reg)
                    found = true;
            if (!found)
                vec_push_val(&mf->used_callee_saved, Reg, iv->reg);
        }
    }

    /* rewrite the instructions */
    for (size_t i = 0; i < vec_len(&mf->blocks); i++) {
        MBlock *blk = &vec_get(&mf->blocks, MBlock, i);
        Vec out;
        vec_init(&out, mf->arena, sizeof(MInst));
        for (size_t k = 0; k < vec_len(&blk->insts); k++)
            rewrite_inst(mf, &out, &vec_get(&blk->insts, MInst, k));
        blk->insts = out;
    }
}
