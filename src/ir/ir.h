/* Intermediate representation: typed three-address code in basic blocks. */
#ifndef NCC_IR_IR_H
#define NCC_IR_IR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "ast/ast.h"
#include "sema/sema.h"
#include "util/arena.h"
#include "util/vec.h"

typedef enum { MT_VOID, MT_I8, MT_I16, MT_I32, MT_I64, MT_F32, MT_F64 } MachineType;

typedef enum {
    IR_NOP,
    IR_MOV,
    IR_LOAD,
    IR_STORE,
    IR_ADDR,
    IR_ADD,
    IR_SUB,
    IR_MUL,
    IR_SDIV,
    IR_UDIV,
    IR_SREM,
    IR_UREM,
    IR_AND,
    IR_OR,
    IR_XOR,
    IR_SHL,
    IR_LSHR,
    IR_ASHR,
    IR_NEG,
    IR_NOT,
    IR_CMP,
    IR_CONV,
    IR_JMP,
    IR_BR,
    IR_SWITCH,
    IR_RET,
    IR_CALL,
    IR_ALLOCA,
    IR_STACK_SAVE,
    IR_STACK_RESTORE,
    IR_MEMCPY,
    IR_MEMSET,
    IR_VA_START,
    IR_VA_ARG,
    IR_VA_END,
    IR_VA_COPY
} IrOp;

typedef enum {
    CMP_EQ,
    CMP_NE,
    CMP_SLT,
    CMP_SLE,
    CMP_SGT,
    CMP_SGE,
    CMP_ULT,
    CMP_ULE,
    CMP_UGT,
    CMP_UGE
} IrCmp;

typedef enum {
    CV_TRUNC,
    CV_SEXT,
    CV_ZEXT,
    CV_TO_BOOL,
    CV_F2SI,
    CV_F2UI,
    CV_SI2F,
    CV_UI2F,
    CV_FEXT,
    CV_FTRUNC,
    CV_BITCAST,
    CV_PTR2INT,
    CV_INT2PTR
} IrConv;

typedef enum { ADDR_VREG, ADDR_SLOT, ADDR_GLOBAL } AddrKind;

enum { IR_VOLATILE = 1u << 0, IR_UNSIGNED = 1u << 1 };

typedef struct IrAddr {
    AddrKind    kind;
    int         base;  /* ADDR_VREG: the base register; ADDR_SLOT: the slot */
    int         index; /* index register or -1 */
    unsigned    scale; /* 1, 2, 4, 8 */
    int64_t     disp;
    const char *sym; /* ADDR_GLOBAL */
} IrAddr;

typedef enum { OP_VREG, OP_IMM, OP_ADDR } OperandKind;

typedef struct IrOperand {
    OperandKind kind;
    MachineType ty;
    int         vreg;
    uint64_t    imm; /* integer bits, or the IEEE-754 pattern for floats */
    IrAddr      addr;
} IrOperand;

typedef struct IrArg {
    IrOperand   op;   /* the value; for aggregates, the address */
    MachineType ty;
    uint64_t    size; /* aggregate size in bytes; 0 for scalars */
    unsigned    align;
    bool        is_aggregate;
    const Type *type;
} IrArg;

typedef struct IrCall {
    const char *sym;   /* direct callee, or NULL */
    IrOperand   callee; /* indirect callee */
    IrArg      *args;
    size_t      nargs;
    bool        variadic;
    bool        ret_aggregate;
    int         ret_slot;
    uint64_t    ret_size;
    unsigned    ret_align;
    const Type *ret_type;
} IrCall;

typedef struct IrCase {
    uint64_t value;
    int      block;
} IrCase;

typedef struct IrSwitch {
    IrCase     *cases;
    size_t      ncases;
    int         default_block;
    MachineType ty;
} IrSwitch;

typedef struct IrInst {
    IrOp        op;
    MachineType ty;      /* type of the operation */
    int         dst;     /* destination virtual register, or -1 */
    IrOperand   a, b;
    IrAddr      addr;
    unsigned    flags;
    IrCmp       cmp;
    IrConv      conv;
    int         target;  /* JMP, BR */
    int         target2; /* BR */
    uint64_t    size;    /* MEMCPY, MEMSET, VA_ARG */
    unsigned    align;
    SrcLoc      loc;
    IrCall     *call;
    IrSwitch   *sw;
} IrInst;

typedef struct IrSlot {
    const char *name;
    uint64_t    size;
    unsigned    align;
    bool        is_param;
    bool        is_ret;
    const Type *type;
} IrSlot;

typedef struct IrBlock {
    Vec insts; /* IrInst */
    int id;
} IrBlock;

typedef struct IrFunc {
    const char *name;
    bool        is_static;
    bool        is_variadic;
    MachineType ret_ty;
    bool        ret_aggregate;
    uint64_t    ret_size;
    unsigned    ret_align;
    int         ret_slot;
    const Type *ret_type;
    Vec         params;     /* int: slot index, in declaration order */
    Vec         slots;      /* IrSlot */
    Vec         blocks;     /* IrBlock */
    Vec         vreg_types; /* MachineType, indexed by virtual register */
    int         num_vregs;
    bool        has_alloca;
    SrcLoc      loc;
} IrFunc;

typedef struct IrReloc {
    uint64_t    offset;
    const char *sym;
    int64_t     addend;
} IrReloc;

typedef struct IrGlobal {
    const char *name;
    bool        is_static;
    bool        is_const;
    bool        is_bss;
    bool        is_string;
    bool        is_wide; /* a wide string literal: not a C string section */
    uint64_t    size;
    unsigned    align;
    Vec         bytes;  /* unsigned char */
    Vec         relocs; /* IrReloc */
} IrGlobal;

typedef struct IrModule {
    Arena *arena;
    Vec    funcs;   /* IrFunc * */
    Vec    globals; /* IrGlobal * */
} IrModule;

MachineType ir_mt_of(const Type *t);
const char *ir_op_str(IrOp op);
const char *ir_mt_str(MachineType t);
const char *ir_conv_str(IrConv c);
const char *ir_cmp_str(IrCmp c);

IrModule *ir_build_module(Sema *sema, TranslationUnit *tu);
void      ir_print(const IrModule *mod, FILE *out);
void      ir_optimize(IrModule *mod, int level);

#endif /* NCC_IR_IR_H */
