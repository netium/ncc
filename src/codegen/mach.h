/* Machine-level intermediate representation for the x86-64 back end. */
#ifndef NCC_CODEGEN_MACH_H
#define NCC_CODEGEN_MACH_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "ir/ir.h"
#include "util/arena.h"
#include "util/vec.h"

typedef enum {
    RAX = 0,
    RCX,
    RDX,
    RBX,
    RSP,
    RBP,
    RSI,
    RDI,
    R8,
    R9,
    R10,
    R11,
    R12,
    R13,
    R14,
    R15,
    XMM0 = 16,
    XMM1,
    XMM2,
    XMM3,
    XMM4,
    XMM5,
    XMM6,
    XMM7,
    XMM8,
    XMM9,
    XMM10,
    XMM11,
    XMM12,
    XMM13,
    XMM14,
    XMM15,
    REG_NONE = 64
} Reg;

typedef enum { REG_GPR, REG_XMM } RegClass;

typedef enum {
    M_NOP,
    M_MOV,      /* dst = a */
    M_LEA,      /* dst = &a */
    M_ADD,      /* dst += a */
    M_SUB,      /* dst -= a */
    M_IMUL,     /* dst *= a */
    M_IDIV,     /* rdx:rax /= a */
    M_DIV,      /* rdx:rax /= a (unsigned) */
    M_AND,
    M_OR,
    M_XOR,
    M_SHL,      /* dst <<= cl or imm */
    M_SHR,
    M_SAR,
    M_NEG,
    M_NOT,
    M_CMP,      /* flags of (a - b): a is the left operand */
    M_TEST,
    M_SETCC,    /* dst = cc */
    M_MOVZX,    /* dst = zero-extended a */
    M_MOVSX,    /* dst = sign-extended a */
    M_CQO,      /* sign-extend rax into rdx */
    M_CDQ,
    M_XOR_ZERO, /* dst = 0 (xor) */
    M_JMP,
    M_JCC,
    M_CALL,
    M_CALL_IND,
    M_RET,
    M_PUSH,
    M_POP,
    M_LEAVE,
    M_LABEL,
    M_MOVSS,
    M_MOVSD,
    M_ADDSS,
    M_ADDSD,
    M_SUBSS,
    M_SUBSD,
    M_MULSS,
    M_MULSD,
    M_DIVSS,
    M_DIVSD,
    M_UCOMISS,
    M_UCOMISD,
    M_CVTSI2SS,
    M_CVTSI2SD,
    M_CVTSS2SI,
    M_CVTSD2SI,
    M_CVTSS2SD,
    M_CVTSD2SS,
    M_XORPS,
    M_XORPD,
    M_MOVQ,     /* between a general register and an XMM register */
    M_MOVD,
    M_PARMOV,   /* a set of simultaneous moves */
    M_CMOV,     /* dst = cc ? a : dst */
    M_SUB_RSP,
    M_ADD_RSP,
    M_AND_RSP,
    M_SHR_IMM,  /* dst >>= imm */
    M_AND_IMM,  /* dst &= imm */
    M_OR_IMM,
    M_ADD_IMM,
    M_XOR_IMM,
    M_GOTPCREL /* dst = the address of an external symbol, through the GOT */
} MOp;

/* x86 condition codes. */
typedef enum {
    CC_O,
    CC_NO,
    CC_B,
    CC_AE,
    CC_E,
    CC_NE,
    CC_BE,
    CC_A,
    CC_S,
    CC_NS,
    CC_P,
    CC_NP,
    CC_L,
    CC_GE,
    CC_LE,
    CC_G
} CondCode;

typedef enum {
    MOP_NONE,
    MOP_VREG,
    MOP_REG,
    MOP_MEM,
    MOP_IMM,
    MOP_SYM,
    MOP_LABEL
} MOperandKind;

typedef struct MOperand {
    MOperandKind kind;
    int          vreg;   /* MOP_VREG */
    Reg          reg;    /* MOP_REG, or the base register of MOP_MEM */
    int          index_vreg;
    Reg          index_reg;
    unsigned     scale;
    int64_t      disp;
    const char  *sym;    /* MOP_SYM, or a RIP-relative MOP_MEM */
    int          label;
    uint64_t     imm;
} MOperand;

typedef struct MovePair {
    MOperand src;
    MOperand dst;
    unsigned size; /* width of the move in bytes */
} MovePair;

typedef struct MInst {
    MOp      op;
    unsigned size;    /* operand size in bytes */
    MOperand dst;
    MOperand a;
    MOperand b;
    CondCode cc;
    const char *sym;  /* call target */
    int      label;   /* jump target or label id */
    Vec     *moves;   /* M_PARMOV: MovePair */
    SrcLoc   loc;
    bool     is_call;
} MInst;

/* Argument classification (System V AMD64). */
typedef enum { CLS_NONE, CLS_INTEGER, CLS_SSE, CLS_MEMORY } ArgClass;

/* ---- frame layout ---- */

typedef struct FrameSlot {
    int64_t  offset; /* from %rbp; positive for incoming stack arguments */
    uint64_t size;
    unsigned align;
    bool     is_param;
    bool     in_regs;  /* a parameter that arrives in registers */
    int      nregs;
    Reg      regs[2];
    ArgClass cls[2];
} FrameSlot;

typedef struct Frame {
    Vec     slots;        /* FrameSlot, indexed like IrFunc.slots */
    int64_t frame_size;   /* bytes below %rbp, multiple of 16 */
    int64_t spill_base;   /* offset of the first spill slot */
    int64_t callee_save_off; /* area for the callee-saved registers */
    int     num_spills;
    int64_t reg_save_off; /* register save area for variadic functions, or 0 */
    int64_t ret_ptr_off;  /* slot holding the hidden return pointer, or 0 */
    int64_t stack_args;   /* bytes of incoming stack arguments */
    int64_t va_stack_off; /* offset of the first variadic stack argument */
    int     va_nint;      /* general registers used by the named parameters */
    int     va_nsse;      /* vector registers used by the named parameters */
    bool    has_ret_ptr;
    bool    is_variadic;
    bool    ret_in_memory;
    bool    ret_in_regs;
    int     ret_nclasses;
    ArgClass ret_cls[2];
} Frame;

typedef struct ArgInfo {
    ArgClass cls[2];   /* one class per eightbyte */
    int      nclasses; /* 1 or 2; 0 for a memory-class argument */
    bool     memory;
    uint64_t size;
    unsigned align;
} ArgInfo;

void abi_classify(uint64_t size, unsigned align, const Type *type, ArgInfo *out);

/* Which registers of a class are used to pass arguments, in order. */
extern const Reg abi_int_args[6];
extern const Reg abi_sse_args[8];

void frame_layout(const IrFunc *fn, Frame *fr, Arena *arena);
int64_t frame_slot_offset(const Frame *fr, int slot);

typedef struct MBlock {
    Vec  insts; /* MInst */
    int  label;
    bool reachable;
} MBlock;

typedef struct ConstEntry {
    uint64_t bits;
    unsigned size; /* 4 or 8 */
    int      label;
} ConstEntry;

typedef struct JumpTable {
    int label;
    Vec entries; /* int: target labels */
} JumpTable;

/* ---- per-function code generation ---- */

typedef struct MFunc {
    const IrFunc   *fn;
    const IrModule *mod; /* the module, to tell defined symbols from external ones */
    Frame         frame;
    Vec           blocks; /* MBlock, one per IR block */
    Vec           vreg_reg;   /* Reg per virtual register; REG_NONE when spilled */
    Vec           vreg_spill; /* spill slot index per vreg, -1 when in a register */
    Vec           vreg_class; /* RegClass per vreg */
    Vec           spill_off;  /* int64_t: frame offset of each spill slot */
    Vec           used_callee_saved; /* Reg */
    Vec           const_pool;        /* ConstEntry */
    Vec           jump_tables;       /* JumpTable */
    Vec           syms;              /* const char *: external symbols referenced */
    int           num_vregs;
    int           cur_block;
    int           next_label;
    Arena        *arena;
    Diag         *diag;
} MFunc;

void isel_function(MFunc *mf);
void regalloc_function(MFunc *mf);
void emit_function(MFunc *mf, FILE *out);

MOperand m_vreg(int vreg);
MOperand m_reg(Reg r);
MOperand m_imm(uint64_t v);
MOperand m_sym(const char *s);
MOperand m_label(int l);
MOperand m_mem(Reg base, int64_t disp);
MOperand m_mem_vreg(int base_vreg, int index_vreg, unsigned scale, int64_t disp);
MOperand m_none(void);

#endif /* NCC_CODEGEN_MACH_H */
