/* Assembly emission: machine instructions to AT&T syntax for Mach-O. */
#include "codegen/mach.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util/strbuf.h"

static const char *const gpr_names[16][4] = {
    { "al", "ax", "eax", "rax" },   { "cl", "cx", "ecx", "rcx" },
    { "dl", "dx", "edx", "rdx" },   { "bl", "bx", "ebx", "rbx" },
    { "spl", "sp", "esp", "rsp" },  { "bpl", "bp", "ebp", "rbp" },
    { "sil", "si", "esi", "rsi" },  { "dil", "di", "edi", "rdi" },
    { "r8b", "r8w", "r8d", "r8" },  { "r9b", "r9w", "r9d", "r9" },
    { "r10b", "r10w", "r10d", "r10" }, { "r11b", "r11w", "r11d", "r11" },
    { "r12b", "r12w", "r12d", "r12" }, { "r13b", "r13w", "r13d", "r13" },
    { "r14b", "r14w", "r14d", "r14" }, { "r15b", "r15w", "r15d", "r15" },
};

static void put_reg(StrBuf *sb, Reg r, unsigned size)
{
    if (r >= XMM0 && r < REG_NONE) {
        sb_printf(sb, "%%xmm%d", (int)(r - XMM0));
        return;
    }
    if (r >= 16) {
        sb_puts(sb, "<reg?>");
        return;
    }
    unsigned idx = size == 1 ? 0 : (size == 2 ? 1 : (size == 4 ? 2 : 3));
    sb_printf(sb, "%%%s", gpr_names[r][idx]);
}

static void put_operand(StrBuf *sb, const MOperand *op, unsigned size)
{
    switch (op->kind) {
    case MOP_REG:
        put_reg(sb, op->reg, size);
        break;
    case MOP_IMM: {
        /* truncate to the operand size so that narrow forms assemble */
        uint64_t v = op->imm;
        if (size == 1)
            v &= 0xff;
        else if (size == 2)
            v &= 0xffff;
        else if (size == 4)
            v &= 0xffffffffu;
        sb_printf(sb, "$%lld", (long long)v);
        break;
    }
    case MOP_SYM:
        sb_printf(sb, "_%s", op->sym);
        break;
    case MOP_LABEL:
        sb_printf(sb, ".L%d", op->label);
        break;
    case MOP_MEM:
        if (op->label >= 0) {
            sb_printf(sb, ".L%d(%%rip)", op->label);
            break;
        }
        if (op->sym) {
            if (op->disp)
                sb_printf(sb, "_%s%+lld(%%rip)", op->sym, (long long)op->disp);
            else
                sb_printf(sb, "_%s(%%rip)", op->sym);
            break;
        }
        if (op->reg == REG_NONE && op->index_reg == REG_NONE) {
            sb_printf(sb, "%lld", (long long)op->disp);
            break;
        }
        if (op->disp)
            sb_printf(sb, "%lld", (long long)op->disp);
        sb_putc(sb, '(');
        if (op->reg != REG_NONE)
            put_reg(sb, op->reg, 8);
        if (op->index_reg != REG_NONE) {
            sb_putc(sb, ',');
            put_reg(sb, op->index_reg, 8);
            sb_printf(sb, ",%u", op->scale ? op->scale : 1);
        }
        sb_putc(sb, ')');
        break;
    default:
        sb_puts(sb, "<none>");
        break;
    }
}

static const char *cc_name(CondCode cc)
{
    switch (cc) {
    case CC_O:
        return "o";
    case CC_NO:
        return "no";
    case CC_B:
        return "b";
    case CC_AE:
        return "ae";
    case CC_E:
        return "e";
    case CC_NE:
        return "ne";
    case CC_BE:
        return "be";
    case CC_A:
        return "a";
    case CC_S:
        return "s";
    case CC_NS:
        return "ns";
    case CC_P:
        return "p";
    case CC_NP:
        return "np";
    case CC_L:
        return "l";
    case CC_GE:
        return "ge";
    case CC_LE:
        return "le";
    case CC_G:
        return "g";
    }
    return "e";
}

static const char *size_suffix(unsigned size)
{
    return size == 1 ? "b" : (size == 2 ? "w" : (size == 4 ? "l" : "q"));
}

/* The widest move x86 can encode for the bytes that remain. */
static unsigned chunk_size(unsigned remaining)
{
    if (remaining >= 8)
        return 8;
    if (remaining >= 4)
        return 4;
    if (remaining >= 2)
        return 2;
    return 1;
}

/* Moves n bytes between a register and memory, one encodable piece at a time.
   Only the first piece lines up with the low bytes of the register, so the
   others go through a shifted copy in %r10. */
static void put_partial_mov(StrBuf *sb, const MOperand *mem, Reg reg, unsigned n, bool to_mem)
{
    for (unsigned off = 0; off < n;) {
        unsigned c = chunk_size(n - off);
        MOperand m = *mem;
        m.disp += (int64_t)off;
        if (to_mem) {
            if (off == 0) {
                sb_printf(sb, "    mov%s ", size_suffix(c));
                put_reg(sb, reg, c);
                sb_puts(sb, ", ");
                put_operand(sb, &m, c);
                sb_putc(sb, '\n');
            } else {
                sb_puts(sb, "    movq ");
                put_reg(sb, reg, 8);
                sb_puts(sb, ", %r10\n");
                sb_printf(sb, "    shrq $%u, %%r10\n", 8 * off);
                sb_printf(sb, "    mov%s ", size_suffix(c));
                put_reg(sb, R10, c);
                sb_puts(sb, ", ");
                put_operand(sb, &m, c);
                sb_putc(sb, '\n');
            }
        } else {
            if (off == 0) {
                sb_printf(sb, "    mov%s ", size_suffix(c));
                put_operand(sb, &m, c);
                sb_puts(sb, ", ");
                put_reg(sb, reg, c);
                sb_putc(sb, '\n');
            } else {
                /* a zero-extending load keeps the scratch register clean */
                const char *ld = c == 1 ? "movzbl" : (c == 2 ? "movzwl" : (c == 4 ? "movl" : "movq"));
                sb_printf(sb, "    %s ", ld);
                put_operand(sb, &m, c);
                sb_puts(sb, ", ");
                put_reg(sb, R10, c == 8 ? 8 : 4);
                sb_putc(sb, '\n');
                sb_printf(sb, "    shlq $%u, %%r10\n", 8 * off);
                sb_puts(sb, "    orq %r10, ");
                put_reg(sb, reg, 8);
                sb_putc(sb, '\n');
            }
        }
        off += c;
    }
}

static const char *mnemonic(MOp op, unsigned size, const MInst *in)
{
    static char buf[24];
    const char *base = NULL;
    switch (op) {
    case M_MOV:
        base = "mov";
        break;
    case M_LEA:
        return "leaq";
    case M_ADD:
    case M_ADD_IMM:
        base = "add";
        break;
    case M_SUB:
        base = "sub";
        break;
    case M_IMUL:
        base = "imul";
        break;
    case M_IDIV:
        base = "idiv";
        break;
    case M_DIV:
        base = "div";
        break;
    case M_AND:
    case M_AND_IMM:
        base = "and";
        break;
    case M_OR:
    case M_OR_IMM:
        base = "or";
        break;
    case M_XOR:
    case M_XOR_IMM:
        base = "xor";
        break;
    case M_SHL:
        base = "shl";
        break;
    case M_SHR:
    case M_SHR_IMM:
        base = "shr";
        break;
    case M_SAR:
        base = "sar";
        break;
    case M_NEG:
        base = "neg";
        break;
    case M_NOT:
        base = "not";
        break;
    case M_CMP:
        base = "cmp";
        break;
    case M_TEST:
        base = "test";
        break;
    case M_MOVZX:
        return size == 1 ? "movzbl" : "movzwl";
    case M_MOVSX: {
        unsigned to = in->b.kind == MOP_IMM ? (unsigned)in->b.imm : 8;
        if (size == 1)
            return to == 4 ? "movsbl" : "movsbq";
        if (size == 2)
            return to == 4 ? "movswl" : "movswq";
        return "movslq";
    }
    case M_CQO:
        return "cqto";
    case M_CDQ:
        return "cltd";
    case M_XOR_ZERO:
        return "xorl";
    case M_MOVSS:
        return "movss";
    case M_MOVSD:
        return "movsd";
    case M_ADDSS:
        return "addss";
    case M_ADDSD:
        return "addsd";
    case M_SUBSS:
        return "subss";
    case M_SUBSD:
        return "subsd";
    case M_MULSS:
        return "mulss";
    case M_MULSD:
        return "mulsd";
    case M_DIVSS:
        return "divss";
    case M_DIVSD:
        return "divsd";
    case M_UCOMISS:
        return "ucomiss";
    case M_UCOMISD:
        return "ucomisd";
    case M_CVTSI2SS:
        return size == 8 ? "cvtsi2ssq" : "cvtsi2ssl";
    case M_CVTSI2SD:
        return size == 8 ? "cvtsi2sdq" : "cvtsi2sdl";
    case M_CVTSS2SI:
        return size == 8 ? "cvttss2siq" : "cvttss2sil";
    case M_CVTSD2SI:
        return size == 8 ? "cvttsd2siq" : "cvttsd2sil";
    case M_CVTSS2SD:
        return "cvtss2sd";
    case M_CVTSD2SS:
        return "cvtsd2ss";
    case M_XORPS:
        return "xorps";
    case M_XORPD:
        return "xorpd";
    case M_MOVQ:
        return "movq";
    case M_MOVD:
        return "movd";
    case M_PUSH:
        return "pushq";
    case M_POP:
        return "popq";
    case M_LEAVE:
        return "leave";
    case M_RET:
        return "retq";
    case M_SUB_RSP:
        return "subq";
    case M_ADD_RSP:
        return "addq";
    case M_AND_RSP:
        return "andq";
    default:
        return "nop";
    }
    if (!base)
        return "nop";
    snprintf(buf, sizeof buf, "%s%s", base, size_suffix(size));
    return buf;
}

static bool operands_equal(const MOperand *a, const MOperand *b)
{
    if (a->kind != b->kind)
        return false;
    switch (a->kind) {
    case MOP_REG:
        return a->reg == b->reg;
    case MOP_IMM:
        return a->imm == b->imm;
    case MOP_MEM:
        return a->reg == b->reg && a->index_reg == b->index_reg && a->disp == b->disp &&
               a->scale == b->scale && a->sym == b->sym && a->label == b->label;
    case MOP_SYM:
        return a->sym == b->sym;
    case MOP_LABEL:
        return a->label == b->label;
    default:
        return true;
    }
}

static void put_mov(StrBuf *sb, const MOperand *dst, const MOperand *src, unsigned size)
{
    if (dst->kind == MOP_MEM && src->kind == MOP_MEM) {
        sb_puts(sb, "    movq ");
        put_operand(sb, src, 8);
        sb_puts(sb, ", %r10\n    movq %r10, ");
        put_operand(sb, dst, 8);
        sb_putc(sb, '\n');
        return;
    }
    sb_printf(sb, "    mov%s ", size_suffix(size));
    put_operand(sb, src, size);
    sb_puts(sb, ", ");
    put_operand(sb, dst, size);
    sb_putc(sb, '\n');
}

/* Emits a set of simultaneous moves. */
static void put_parmov(StrBuf *sb, Vec *moves, unsigned default_size)
{
    size_t n = vec_len(moves);
    if (n == 0)
        return;
    /* work on a private copy so that cycles can be broken */
    MovePair *work = (MovePair *)malloc(n * sizeof(MovePair));
    bool *done = (bool *)calloc(n, sizeof(bool));
    if (!work || !done) {
        free(work);
        free(done);
        return;
    }
    for (size_t i = 0; i < n; i++)
        work[i] = vec_get(moves, MovePair, i);

    for (;;) {
        bool progress = false;
        size_t remaining = 0;
        for (size_t i = 0; i < n; i++) {
            if (done[i])
                continue;
            remaining++;
            bool blocked = false;
            for (size_t j = 0; j < n; j++) {
                if (done[j] || j == i)
                    continue;
                if (operands_equal(&work[j].src, &work[i].dst))
                    blocked = true;
            }
            if (!blocked) {
                put_mov(sb, &work[i].dst, &work[i].src, work[i].size ? work[i].size : default_size);
                done[i] = true;
                progress = true;
                remaining--;
            }
        }
        if (remaining == 0)
            break;
        if (progress)
            continue;
        /* break a cycle by saving one destination in %r10 */
        for (size_t i = 0; i < n; i++) {
            if (done[i])
                continue;
            sb_puts(sb, "    movq ");
            put_operand(sb, &work[i].dst, 8);
            sb_puts(sb, ", %r10\n");
            (void)default_size;
            MOperand scratch = m_reg(R10);
            for (size_t j = 0; j < n; j++)
                if (!done[j] && operands_equal(&work[j].src, &work[i].dst))
                    work[j].src = scratch;
            break;
        }
    }
    free(work);
    free(done);
}

static void put_epilogue(StrBuf *sb, const MFunc *mf)
{
    const Frame *fr = &mf->frame;
    if (fr->ret_in_memory) {
        sb_printf(sb, "    movq %lld(%%rbp), %%rax\n", (long long)fr->ret_ptr_off);
    } else if (fr->ret_in_regs && mf->fn->ret_slot >= 0) {
        int64_t base = frame_slot_offset(fr, mf->fn->ret_slot);
        int nint = 0, nsse = 0;
        for (int k = 0; k < fr->ret_nclasses; k++) {
            int64_t off = base + 8 * k;
            uint64_t remaining = mf->fn->ret_size > (uint64_t)(8 * k)
                                     ? mf->fn->ret_size - (uint64_t)(8 * k)
                                     : 0;
            unsigned chunk = remaining >= 8 ? 8 : (unsigned)remaining;
            if (chunk == 0)
                continue;
            if (fr->ret_cls[k] == CLS_INTEGER) {
                Reg r = nint++ == 0 ? RAX : RDX;
                MOperand mem = m_mem(RBP, off);
                put_partial_mov(sb, &mem, r, chunk, false);
            } else {
                Reg r = nsse++ == 0 ? XMM0 : XMM1;
                if (chunk == 4 || chunk == 8) {
                    sb_printf(sb, "    mov%s %lld(%%rbp), ", chunk == 4 ? "ss" : "sd",
                              (long long)off);
                    put_reg(sb, r, 8);
                    sb_putc(sb, '\n');
                } else {
                    /* move the bytes through a general register */
                    MOperand mem = m_mem(RBP, off);
                    put_partial_mov(sb, &mem, R10, chunk, false);
                    sb_puts(sb, "    movq %r10, ");
                    put_reg(sb, r, 8);
                    sb_putc(sb, '\n');
                }
            }
        }
    }
    static const Reg callee[] = { RBX, R12, R13, R14, R15 };
    for (size_t i = 0; i < vec_len(&mf->used_callee_saved); i++) {
        Reg r = vec_get(&mf->used_callee_saved, Reg, i);
        for (size_t k = 0; k < 5; k++) {
            if (callee[k] == r) {
                sb_printf(sb, "    movq %lld(%%rbp), ", (long long)(fr->callee_save_off + 8 * (int)k));
                put_reg(sb, r, 8);
                sb_putc(sb, '\n');
            }
        }
    }
    sb_puts(sb, "    leave\n    retq\n");
}

static void put_inst(StrBuf *sb, const MFunc *mf, const MInst *in)
{
    unsigned size = in->size ? in->size : 8;
    switch (in->op) {
    case M_NOP:
        return;
    case M_JMP:
        if (in->label == -2)
            sb_puts(sb, "    jmp *%rcx\n");
        else if (in->label >= 0)
            sb_printf(sb, "    jmp .L%d\n", in->label);
        return;
    case M_JCC:
        sb_printf(sb, "    j%s .L%d\n", cc_name(in->cc), in->label);
        return;
    case M_CALL:
        sb_printf(sb, "    callq _%s\n", in->sym);
        return;
    case M_CALL_IND:
        sb_puts(sb, "    callq *%r11\n");
        return;
    case M_RET:
        put_epilogue(sb, mf);
        return;
    case M_PARMOV:
        put_parmov(sb, in->moves, 8);
        return;
    case M_SETCC:
        sb_printf(sb, "    set%s ", cc_name(in->cc));
        put_operand(sb, &in->dst, 1);
        sb_putc(sb, '\n');
        return;
    case M_CMOV:
        sb_printf(sb, "    cmov%s%s ", cc_name(in->cc), size_suffix(size));
        put_operand(sb, &in->a, size);
        sb_puts(sb, ", ");
        put_operand(sb, &in->dst, size);
        sb_putc(sb, '\n');
        return;
    case M_MOVZX:
    case M_MOVSX: {
        /* b holds the width of the destination */
        bool sign = in->op == M_MOVSX;
        unsigned to = in->b.kind == MOP_IMM ? (unsigned)in->b.imm : 4;
        unsigned dst_size = to == 4 ? 4 : 8;
        const char *mn;
        if (size >= 8) {
            /* nothing to extend */
            mn = "movq";
            dst_size = 8;
        } else if (size == 4) {
            /* a 32-bit move already zero-extends; sign extension needs movslq */
            if (sign && dst_size == 8)
                mn = "movslq";
            else {
                mn = "movl";
                dst_size = 4;
            }
        } else if (size == 2) {
            mn = sign ? (dst_size == 4 ? "movswl" : "movswq")
                      : (dst_size == 4 ? "movzwl" : "movzwq");
        } else {
            mn = sign ? (dst_size == 4 ? "movsbl" : "movsbq")
                      : (dst_size == 4 ? "movzbl" : "movzbq");
        }
        sb_printf(sb, "    %s ", mn);
        put_operand(sb, &in->a, size);
        sb_puts(sb, ", ");
        put_operand(sb, &in->dst, dst_size);
        sb_putc(sb, '\n');
        return;
    }
    case M_CQO:
    case M_CDQ:
    case M_LEAVE:
        sb_printf(sb, "    %s\n", mnemonic(in->op, size, in));
        return;
    case M_XOR_ZERO:
        sb_puts(sb, "    xorl ");
        put_operand(sb, &in->dst, 4);
        sb_puts(sb, ", ");
        put_operand(sb, &in->dst, 4);
        sb_putc(sb, '\n');
        return;
    case M_GOTPCREL:
        sb_printf(sb, "    movq _%s@GOTPCREL(%%rip), ", in->sym);
        put_operand(sb, &in->dst, 8);
        sb_putc(sb, '\n');
        return;
    case M_SUB_RSP:
    case M_ADD_RSP:
    case M_AND_RSP:
        sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
        put_operand(sb, &in->a, 8);
        sb_puts(sb, ", %rsp\n");
        return;
    case M_SHL:
    case M_SHR:
    case M_SAR:
    case M_SHR_IMM:
        sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
        if (in->a.kind == MOP_IMM)
            put_operand(sb, &in->a, 1);
        else
            sb_puts(sb, "%cl");
        sb_puts(sb, ", ");
        put_operand(sb, &in->dst, size);
        sb_putc(sb, '\n');
        return;
    case M_NEG:
    case M_NOT:
        sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
        put_operand(sb, &in->dst, size);
        sb_putc(sb, '\n');
        return;
    case M_PUSH:
    case M_POP:
        sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
        put_operand(sb, &in->a, 8);
        sb_putc(sb, '\n');
        return;
    case M_CMP:
    case M_TEST:
        sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
        put_operand(sb, &in->b, size);
        sb_puts(sb, ", ");
        put_operand(sb, &in->a, size);
        sb_putc(sb, '\n');
        return;
    case M_UCOMISS:
    case M_UCOMISD:
        sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
        put_operand(sb, &in->b, size);
        sb_puts(sb, ", ");
        put_operand(sb, &in->a, size);
        sb_putc(sb, '\n');
        return;
    default:
        break;
    }
    /* three-address style: dst op= a, or dst = a op b */
    sb_printf(sb, "    %s ", mnemonic(in->op, size, in));
    switch (in->op) {
    case M_MOV:
    case M_LEA:
    case M_MOVSS:
    case M_MOVSD:
    case M_MOVQ:
    case M_MOVD:
    case M_CVTSS2SD:
    case M_CVTSD2SS:
    case M_CVTSI2SS:
    case M_CVTSI2SD:
    case M_CVTSS2SI:
    case M_CVTSD2SI:
        put_operand(sb, &in->a, size);
        sb_puts(sb, ", ");
        put_operand(sb, &in->dst, size);
        break;
    case M_IDIV:
    case M_DIV:
        put_operand(sb, &in->a, size);
        break;
    default:
        put_operand(sb, &in->a, size);
        sb_puts(sb, ", ");
        put_operand(sb, &in->dst, size);
        break;
    }
    sb_putc(sb, '\n');
}

void emit_function(MFunc *mf, FILE *out)
{
    StrBuf sb;
    sb_init(&sb, mf->arena);
    const IrFunc *fn = mf->fn;
    const Frame *fr = &mf->frame;

    sb_puts(&sb, "    .section __TEXT,__text\n");
    if (!fn->is_static)
        sb_printf(&sb, "    .globl _%s\n", fn->name);
    sb_puts(&sb, "    .p2align 4\n");
    sb_printf(&sb, "_%s:\n", fn->name);
    sb_puts(&sb, "    pushq %rbp\n    movq %rsp, %rbp\n");
    if (fr->frame_size)
        sb_printf(&sb, "    subq $%lld, %%rsp\n", (long long)fr->frame_size);

    static const Reg callee[] = { RBX, R12, R13, R14, R15 };
    for (size_t i = 0; i < vec_len(&mf->used_callee_saved); i++) {
        Reg r = vec_get(&mf->used_callee_saved, Reg, i);
        for (size_t k = 0; k < 5; k++) {
            if (callee[k] == r) {
                sb_puts(&sb, "    movq ");
                put_reg(&sb, r, 8);
                sb_printf(&sb, ", %lld(%%rbp)\n", (long long)(fr->callee_save_off + 8 * (int)k));
            }
        }
    }
    if (fr->has_ret_ptr)
        sb_printf(&sb, "    movq %%rdi, %lld(%%rbp)\n", (long long)fr->ret_ptr_off);

    /* store the register parameters into their slots */
    for (size_t i = 0; i < vec_len(&fn->params); i++) {
        int slot = vec_get(&fn->params, int, i);
        const FrameSlot *fs = &vec_get(&fr->slots, FrameSlot, (size_t)slot);
        if (!fs->in_regs)
            continue;
        for (int k = 0; k < fs->nregs; k++) {
            int64_t off = fs->offset + 8 * k;
            uint64_t remaining = fs->size > (uint64_t)(8 * k) ? fs->size - (uint64_t)(8 * k) : 0;
            unsigned chunk = remaining >= 8 ? 8 : (unsigned)remaining;
            if (chunk == 0)
                continue;
            if (fs->cls[k] == CLS_INTEGER) {
                MOperand mem = m_mem(RBP, off);
                put_partial_mov(&sb, &mem, fs->regs[k], chunk, true);
            } else if (chunk == 4 || chunk == 8) {
                sb_printf(&sb, "    mov%s ", chunk == 4 ? "ss" : "sd");
                put_reg(&sb, fs->regs[k], 8);
                sb_printf(&sb, ", %lld(%%rbp)\n", (long long)off);
            } else {
                /* move the bytes through a general register */
                sb_puts(&sb, "    movq ");
                put_reg(&sb, fs->regs[k], 8);
                sb_puts(&sb, ", %r10\n");
                MOperand mem = m_mem(RBP, off);
                put_partial_mov(&sb, &mem, R10, chunk, true);
            }
        }
    }
    if (fn->is_variadic) {
        int64_t base = fr->reg_save_off;
        for (int i = 0; i < 6; i++) {
            sb_printf(&sb, "    movq ");
            put_reg(&sb, abi_int_args[i], 8);
            sb_printf(&sb, ", %lld(%%rbp)\n", (long long)(base + 8 * i));
        }
        sb_puts(&sb, "    testb %al, %al\n");
        sb_printf(&sb, "    je .Lva%d\n", mf->next_label);
        for (int i = 0; i < 8; i++)
            sb_printf(&sb, "    movaps %%xmm%d, %lld(%%rbp)\n", i,
                      (long long)(base + 48 + 16 * i));
        sb_printf(&sb, ".Lva%d:\n", mf->next_label);
        mf->next_label++;
    }

    /* body */
    for (size_t i = 0; i < vec_len(&mf->blocks); i++) {
        MBlock *blk = &vec_get(&mf->blocks, MBlock, i);
        sb_printf(&sb, ".L%d:\n", blk->label);
        for (size_t k = 0; k < vec_len(&blk->insts); k++)
            put_inst(&sb, mf, &vec_get(&blk->insts, MInst, k));
    }

    /* constant pool */
    bool extra_sections = vec_len(&mf->const_pool) > 0 || vec_len(&mf->jump_tables) > 0;
    if (vec_len(&mf->const_pool) > 0) {
        sb_puts(&sb, "    .section __TEXT,__const\n");
        for (size_t i = 0; i < vec_len(&mf->const_pool); i++) {
            ConstEntry *e = &vec_get(&mf->const_pool, ConstEntry, i);
            sb_printf(&sb, "    .p2align %d\n", e->size == 8 ? 3 : 2);
            sb_printf(&sb, ".L%d:\n", e->label);
            if (e->size == 8)
                sb_printf(&sb, "    .quad %llu\n", (unsigned long long)e->bits);
            else
                sb_printf(&sb, "    .long %u\n", (unsigned)e->bits);
        }
    }
    /* jump tables */
    for (size_t i = 0; i < vec_len(&mf->jump_tables); i++) {
        JumpTable *jt = &vec_get(&mf->jump_tables, JumpTable, i);
        sb_puts(&sb, "    .section __TEXT,__const\n    .p2align 2\n");
        sb_printf(&sb, ".L%d:\n", jt->label);
        for (size_t k = 0; k < vec_len(&jt->entries); k++)
            sb_printf(&sb, "    .long .L%d - .L%d\n", vec_get(&jt->entries, int, k),
                      jt->label);
    }
    if (extra_sections)
        sb_puts(&sb, "    .section __TEXT,__text\n");
    fputs(sb_str(&sb), out);
}
