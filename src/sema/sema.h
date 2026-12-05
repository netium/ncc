/* Semantic analysis: types, conversions, constraint checks, constant
   expressions and initializer flattening. */
#ifndef NCC_SEMA_SEMA_H
#define NCC_SEMA_SEMA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ast/ast.h"
#include "ctx.h"

typedef struct LabelInfo {
    const char *name;
    unsigned    vla_depth;
    SrcLoc      loc;
} LabelInfo;

typedef struct Sema {
    CompilerContext *ctx;
    Arena           *arena;
    InternTable     *intern;
    Diag            *diag;
    TranslationUnit *tu;
    Decl            *cur_func;    /* function whose body is being checked */
    Type            *switch_type; /* promoted type of the enclosing switch */
    Vec              case_values; /* int64_t seen in the current switch */
    int              loop_depth;
    int              switch_depth;
    unsigned         vla_depth;   /* enclosing blocks that declare a VLA */
    Vec              labels;      /* LabelInfo */
    Vec              gotos;       /* LabelInfo */
    Vec              locals;      /* Decl *: block-scope objects of the function */
    Vec              records;     /* Record * laid out, for diagnostics */
    int              str_counter;
} Sema;

Sema *sema_create(CompilerContext *ctx, TranslationUnit *tu);
bool  sema_check(Sema *s);

/* Constant expression evaluation. With allow_addr, address constants such as
   &object and "string" are accepted. */
bool const_eval(Sema *s, Expr *e, ConstVal *out, bool allow_addr);
bool const_eval_int(Sema *s, Expr *e, int64_t *out);
bool const_eval_addr(Sema *s, Expr *e, ConstVal *out);

/* One write produced by flattening an initializer. */
typedef struct InitWrite {
    enum { IW_EXPR, IW_STRING, IW_ZERO } kind;
    uint64_t    offset;   /* byte offset inside the object */
    uint64_t    size;     /* bytes covered by IW_STRING and IW_ZERO */
    Type       *type;     /* type of the value written */
    Expr       *value;    /* IW_EXPR: the converted expression */
    ConstVal    cv;       /* IW_EXPR: its constant value, when is_const */
    bool        is_const;
    Field      *field;    /* the bit-field written, or NULL */
    const char *data;     /* IW_STRING: bytes */
    const char *sym;      /* IW_STRING: the literal's label */
    uint32_t    len;      /* IW_STRING: number of bytes */
    bool        wide;
} InitWrite;

typedef struct InitPlan {
    Vec      writes;    /* InitWrite, in the order they must be applied */
    uint64_t size;      /* total size of the object */
    uint64_t inferred_len; /* array length inferred from the initializer, or 0 */
    bool     needs_zero; /* the object must be zeroed before the writes */
} InitPlan;

void sema_plan_init(Sema *s, InitPlan *plan);
bool sema_flatten_init(Sema *s, Type *type, Init *init, bool is_static, InitPlan *plan);

/* Expression checking, exposed for the initializer flattener. */
Expr *sema_check_expr(Sema *s, Expr *e);
Expr *sema_decay(Sema *s, Expr *e);
Expr *sema_lvalue_conv(Sema *s, Expr *e);
Expr *sema_assign_conv(Sema *s, Expr *rhs, Type *lt, SrcLoc loc);

/* Resolves pending array sizes, lays out records, checks completeness. */
void sema_resolve_type(Sema *s, Type *t);

/* Size of a type as an expression: a constant, or a runtime expression for a
   variable-length array. The result has type size_t. */
Expr *sema_size_expr(Sema *s, Type *t, SrcLoc loc);

#endif /* NCC_SEMA_SEMA_H */
