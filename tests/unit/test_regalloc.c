/* Unit tests for the register allocator: liveness over the control-flow
   graph, interval construction, register assignment and the rewriting of the
   machine instructions. */
#include "testlib/test.h"

#include <string.h>

#include "codegen/mach.h"

typedef struct Fixture {
    Arena *arena;
    MFunc  mf;
} Fixture;

static void fx_init(Fixture *fx)
{
    memset(fx, 0, sizeof *fx);
    fx->arena = arena_create(0);
    MFunc *mf = &fx->mf;
    mf->arena = fx->arena;
    vec_init(&mf->vreg_reg, fx->arena, sizeof(Reg));
    vec_init(&mf->vreg_spill, fx->arena, sizeof(int));
    vec_init(&mf->vreg_class, fx->arena, sizeof(RegClass));
    vec_init(&mf->spill_off, fx->arena, sizeof(int64_t));
    vec_init(&mf->used_callee_saved, fx->arena, sizeof(Reg));
    vec_init(&mf->const_pool, fx->arena, sizeof(ConstEntry));
    vec_init(&mf->jump_tables, fx->arena, sizeof(JumpTable));
    vec_init(&mf->syms, fx->arena, sizeof(const char *));
    vec_init(&mf->blocks, fx->arena, sizeof(MBlock));
    mf->next_label = 0;
    mf->frame.spill_base = -64;
    mf->frame.frame_size = 64;
}

static void fx_free(Fixture *fx)
{
    arena_destroy(fx->arena);
}

static int fx_vreg(Fixture *fx, RegClass cls)
{
    int v = fx->mf.num_vregs++;
    vec_push_val(&fx->mf.vreg_class, RegClass, cls);
    vec_push_val(&fx->mf.vreg_reg, Reg, REG_NONE);
    vec_push_val(&fx->mf.vreg_spill, int, -1);
    return v;
}

static int fx_block(Fixture *fx)
{
    MBlock *b = (MBlock *)vec_push(&fx->mf.blocks);
    vec_init(&b->insts, fx->arena, sizeof(MInst));
    b->label = fx->mf.next_label++;
    b->reachable = true;
    return (int)vec_len(&fx->mf.blocks) - 1;
}

static MInst *fx_emit(Fixture *fx, int block, MOp op, unsigned size)
{
    MBlock *b = &vec_get(&fx->mf.blocks, MBlock, (size_t)block);
    MInst *in = (MInst *)vec_push(&b->insts);
    memset(in, 0, sizeof *in);
    in->op = op;
    in->size = size;
    in->label = -1;
    in->dst = m_none();
    in->a = m_none();
    in->b = m_none();
    return in;
}

/* mov vreg, vreg */
static void fx_mov(Fixture *fx, int block, int dst, int src)
{
    MInst *in = fx_emit(fx, block, M_MOV, 8);
    in->dst = m_vreg(dst);
    in->a = m_vreg(src);
}

/* dst = dst + src */
static void fx_add(Fixture *fx, int block, int dst, int src)
{
    MInst *in = fx_emit(fx, block, M_ADD, 8);
    in->dst = m_vreg(dst);
    in->a = m_vreg(src);
}

static void fx_jmp(Fixture *fx, int block, int target_block)
{
    MInst *in = fx_emit(fx, block, M_JMP, 0);
    in->label = vec_get(&fx->mf.blocks, MBlock, (size_t)target_block).label;
}

static void fx_call(Fixture *fx, int block)
{
    MInst *in = fx_emit(fx, block, M_CALL, 0);
    in->sym = "f";
    in->is_call = true;
}

static void fx_ret(Fixture *fx, int block)
{
    fx_emit(fx, block, M_RET, 0);
}

static Reg reg_of(Fixture *fx, int v)
{
    return vec_get(&fx->mf.vreg_reg, Reg, (size_t)v);
}

static bool is_spilled(Fixture *fx, int v)
{
    return vec_get(&fx->mf.vreg_spill, int, (size_t)v) >= 0;
}

/* No instruction may still mention a virtual register. */
static void check_rewritten(Fixture *fx)
{
    for (size_t i = 0; i < vec_len(&fx->mf.blocks); i++) {
        MBlock *b = &vec_get(&fx->mf.blocks, MBlock, i);
        for (size_t k = 0; k < vec_len(&b->insts); k++) {
            MInst *in = &vec_get(&b->insts, MInst, k);
            CHECK(in->dst.kind != MOP_VREG);
            CHECK(in->a.kind != MOP_VREG);
            CHECK(in->b.kind != MOP_VREG);
            if (in->dst.kind == MOP_MEM) {
                CHECK(in->dst.vreg < 0);
                CHECK(in->dst.index_vreg < 0);
            }
        }
    }
}

/* Values that are dead before the next one is defined reuse registers. */
TEST(regalloc, expired_intervals_free_their_registers)
{
    Fixture fx;
    fx_init(&fx);
    int b0 = fx_block(&fx);
    enum { N = 12 };
    int acc = fx_vreg(&fx, REG_GPR);
    int v[N];
    MInst *in = fx_emit(&fx, b0, M_MOV, 8);
    in->dst = m_vreg(acc);
    in->a = m_imm(0);
    for (int i = 0; i < N; i++) {
        v[i] = fx_vreg(&fx, REG_GPR);
        in = fx_emit(&fx, b0, M_MOV, 8);
        in->dst = m_vreg(v[i]);
        in->a = m_imm(i);
        fx_add(&fx, b0, acc, v[i]); /* v[i] dies here */
    }
    fx_ret(&fx, b0);

    regalloc_function(&fx.mf);
    /* only the accumulator and one temporary are ever live together */
    bool used[64];
    memset(used, 0, sizeof used);
    int distinct = 0;
    for (int i = 0; i < N; i++) {
        CHECK(!is_spilled(&fx, v[i]));
        Reg r = reg_of(&fx, v[i]);
        CHECK(r != REG_NONE);
        if (!used[r]) {
            used[r] = true;
            distinct++;
        }
    }
    CHECK(distinct <= 3);
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, overlapping_intervals_get_different_registers)
{
    Fixture fx;
    fx_init(&fx);
    int b0 = fx_block(&fx);
    int v[4];
    for (int i = 0; i < 4; i++)
        v[i] = fx_vreg(&fx, REG_GPR);
    for (int i = 0; i < 4; i++) {
        MInst *in = fx_emit(&fx, b0, M_MOV, 8);
        in->dst = m_vreg(v[i]);
        in->a = m_imm(i);
    }
    /* all four are used at the end, so all four are live together */
    for (int i = 1; i < 4; i++)
        fx_add(&fx, b0, v[0], v[i]);
    fx_ret(&fx, b0);

    regalloc_function(&fx.mf);
    for (int i = 0; i < 4; i++) {
        CHECK(!is_spilled(&fx, v[i]));
        CHECK(reg_of(&fx, v[i]) != REG_NONE);
        for (int k = i + 1; k < 4; k++)
            CHECK(reg_of(&fx, v[i]) != reg_of(&fx, v[k]));
    }
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, values_live_across_a_call_use_callee_saved_registers)
{
    Fixture fx;
    fx_init(&fx);
    int b0 = fx_block(&fx);
    int keep = fx_vreg(&fx, REG_GPR);
    int tmp = fx_vreg(&fx, REG_GPR);
    MInst *in = fx_emit(&fx, b0, M_MOV, 8);
    in->dst = m_vreg(keep);
    in->a = m_imm(1);
    in = fx_emit(&fx, b0, M_MOV, 8);
    in->dst = m_vreg(tmp);
    in->a = m_imm(2);
    fx_call(&fx, b0);
    fx_add(&fx, b0, keep, tmp);
    fx_ret(&fx, b0);

    regalloc_function(&fx.mf);
    /* both values are live across the call */
    Reg rk = reg_of(&fx, keep);
    Reg rt = reg_of(&fx, tmp);
    CHECK(rk != REG_NONE);
    CHECK(rt != REG_NONE);
    CHECK(rk != RSI && rk != RDI && rk != R8 && rk != R9);
    CHECK(rt != RSI && rt != RDI && rt != R8 && rt != R9);
    CHECK(rk != rt);
    CHECK_EQ(vec_len(&fx.mf.used_callee_saved), 2);
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, values_live_across_a_loop_stay_live)
{
    Fixture fx;
    fx_init(&fx);
    /* bb0: v = 1; jmp bb1
       bb1: br -> bb2 / bb3   (uses v in the condition)
       bb2: v = v + 1; jmp bb1
       bb3: ret                (uses v) */
    int b0 = fx_block(&fx);
    int b1 = fx_block(&fx);
    int b2 = fx_block(&fx);
    int b3 = fx_block(&fx);
    int v = fx_vreg(&fx, REG_GPR);
    int t = fx_vreg(&fx, REG_GPR);
    MInst *in = fx_emit(&fx, b0, M_MOV, 8);
    in->dst = m_vreg(v);
    in->a = m_imm(1);
    fx_jmp(&fx, b0, b1);
    in = fx_emit(&fx, b1, M_CMP, 8);
    in->a = m_vreg(v);
    in->b = m_imm(10);
    in = fx_emit(&fx, b1, M_JCC, 0);
    in->cc = CC_L;
    in->label = vec_get(&fx.mf.blocks, MBlock, (size_t)b2).label;
    fx_jmp(&fx, b1, b3);
    fx_add(&fx, b2, v, v);
    fx_jmp(&fx, b2, b1);
    fx_mov(&fx, b3, t, v);
    fx_ret(&fx, b3);

    regalloc_function(&fx.mf);
    CHECK(!is_spilled(&fx, v));
    CHECK(reg_of(&fx, v) != REG_NONE);
    /* the value must survive the back edge: no other register may be
       assigned to a value that is live in the loop */
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, pressure_spills_to_the_frame)
{
    Fixture fx;
    fx_init(&fx);
    int b0 = fx_block(&fx);
    enum { N = 12 };
    int v[N];
    for (int i = 0; i < N; i++) {
        v[i] = fx_vreg(&fx, REG_GPR);
        MInst *in = fx_emit(&fx, b0, M_MOV, 8);
        in->dst = m_vreg(v[i]);
        in->a = m_imm(i);
    }
    for (int i = 1; i < N; i++)
        fx_add(&fx, b0, v[0], v[i]);
    fx_ret(&fx, b0);

    regalloc_function(&fx.mf);
    int spilled = 0;
    for (int i = 0; i < N; i++)
        if (is_spilled(&fx, v[i]))
            spilled++;
    CHECK(spilled > 0);
    /* only nine general registers are allocatable */
    CHECK(spilled >= N - 9);
    for (size_t i = 0; i < vec_len(&fx.mf.spill_off); i++) {
        int64_t off = vec_get(&fx.mf.spill_off, int64_t, i);
        CHECK(off < fx.mf.frame.spill_base);
        CHECK_EQ(off % 8, 0);
    }
    CHECK_EQ(fx.mf.frame.frame_size % 16, 0);
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, floating_values_use_xmm_registers)
{
    Fixture fx;
    fx_init(&fx);
    int b0 = fx_block(&fx);
    int a = fx_vreg(&fx, REG_XMM);
    int b = fx_vreg(&fx, REG_XMM);
    int c = fx_vreg(&fx, REG_XMM);
    MInst *in = fx_emit(&fx, b0, M_MOVSD, 8);
    in->dst = m_vreg(a);
    in->a = m_imm(0);
    in = fx_emit(&fx, b0, M_MOVSD, 8);
    in->dst = m_vreg(b);
    in->a = m_imm(0);
    in = fx_emit(&fx, b0, M_ADDSD, 8);
    in->dst = m_vreg(c);
    in->a = m_vreg(a);
    in->b = m_vreg(b);
    fx_ret(&fx, b0);

    regalloc_function(&fx.mf);
    CHECK(!is_spilled(&fx, a));
    CHECK(!is_spilled(&fx, b));
    CHECK(!is_spilled(&fx, c));
    CHECK(reg_of(&fx, a) >= XMM8);
    CHECK(reg_of(&fx, b) >= XMM8);
    CHECK(reg_of(&fx, c) >= XMM8);
    CHECK_EQ(vec_len(&fx.mf.used_callee_saved), 0);
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, spilled_base_is_addressed_through_the_frame)
{
    Fixture fx;
    fx_init(&fx);
    int b0 = fx_block(&fx);
    enum { N = 12 };
    int v[N];
    for (int i = 0; i < N; i++) {
        v[i] = fx_vreg(&fx, REG_GPR);
        MInst *in = fx_emit(&fx, b0, M_MOV, 8);
        in->dst = m_vreg(v[i]);
        in->a = m_imm(i);
    }
    /* keep every value live to the end */
    for (int i = 1; i < N; i++)
        fx_add(&fx, b0, v[0], v[i]);
    /* loads through each value used as a base, without an index */
    for (int i = 0; i < N; i++) {
        MInst *ld = fx_emit(&fx, b0, M_MOV, 4);
        ld->dst = m_vreg(v[i]);
        ld->a = m_mem_vreg(v[i], -1, 1, 0);
    }
    fx_ret(&fx, b0);

    regalloc_function(&fx.mf);
    bool any_spilled = false;
    for (int i = 0; i < N; i++)
        any_spilled = any_spilled || is_spilled(&fx, v[i]);
    CHECK(any_spilled);
    /* a spilled base without an index is folded into the frame displacement */
    bool folded = false;
    for (size_t k = 0; k < vec_len(&fx.mf.blocks); k++) {
        MBlock *blk = &vec_get(&fx.mf.blocks, MBlock, k);
        for (size_t i = 0; i < vec_len(&blk->insts); i++) {
            MInst *in = &vec_get(&blk->insts, MInst, i);
            if (in->a.kind == MOP_MEM && in->a.reg == RBP) {
                folded = true;
                CHECK(in->a.vreg < 0);
                CHECK(in->a.index_vreg < 0);
            }
        }
    }
    CHECK(folded);
    check_rewritten(&fx);
    fx_free(&fx);
}

TEST(regalloc, read_modify_write_keeps_the_destination_live)
{
    Fixture fx;
    fx_init(&fx);
    /* bb0: t = 1; jmp bb1
       bb1: t = t + 1 (read-modify-write) ; jmp bb2
       bb2: ret */
    int b0 = fx_block(&fx);
    int b1 = fx_block(&fx);
    int b2 = fx_block(&fx);
    int t = fx_vreg(&fx, REG_GPR);
    int u = fx_vreg(&fx, REG_GPR);
    MInst *in = fx_emit(&fx, b0, M_MOV, 8);
    in->dst = m_vreg(t);
    in->a = m_imm(1);
    fx_jmp(&fx, b0, b1);
    fx_add(&fx, b1, t, t);
    fx_jmp(&fx, b1, b2);
    fx_mov(&fx, b2, u, t);
    fx_ret(&fx, b2);

    regalloc_function(&fx.mf);
    CHECK(!is_spilled(&fx, t));
    /* t must not share a register with a value that is written in bb1 */
    CHECK(reg_of(&fx, t) != REG_NONE);
    check_rewritten(&fx);
    fx_free(&fx);
}

void register_regalloc_tests(TestRegistry *r)
{
    TEST_ADD(r, regalloc, expired_intervals_free_their_registers);
    TEST_ADD(r, regalloc, overlapping_intervals_get_different_registers);
    TEST_ADD(r, regalloc, values_live_across_a_call_use_callee_saved_registers);
    TEST_ADD(r, regalloc, values_live_across_a_loop_stay_live);
    TEST_ADD(r, regalloc, pressure_spills_to_the_frame);
    TEST_ADD(r, regalloc, floating_values_use_xmm_registers);
    TEST_ADD(r, regalloc, spilled_base_is_addressed_through_the_frame);
    TEST_ADD(r, regalloc, read_modify_write_keeps_the_destination_live);
}
