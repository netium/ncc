/* Abstract syntax tree: expressions, statements, declarations, initializers. */
#ifndef NCC_AST_AST_H
#define NCC_AST_AST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ast/type.h"
#include "diag/source.h"
#include "util/arena.h"
#include "util/vec.h"

typedef enum {
    EX_IDENT,
    EX_INT,
    EX_FLOAT,
    EX_CHAR,
    EX_STRING,
    EX_PAREN,
    EX_CALL,
    EX_BINARY,
    EX_UNARY,
    EX_POSTFIX,
    EX_ASSIGN,
    EX_COND,
    EX_CAST,
    EX_IMPLICIT,
    EX_MEMBER,
    EX_SUBSCRIPT,
    EX_SIZEOF,
    EX_COMPOUND_LIT,
    EX_ADDR,
    EX_DEREF,
    EX_COMMA,
    EX_BUILTIN,
    EX_POISON
} ExprKind;

typedef enum {
    BIN_ADD,
    BIN_SUB,
    BIN_MUL,
    BIN_DIV,
    BIN_MOD,
    BIN_SHL,
    BIN_SHR,
    BIN_LT,
    BIN_GT,
    BIN_LE,
    BIN_GE,
    BIN_EQ,
    BIN_NE,
    BIN_AND,
    BIN_XOR,
    BIN_OR,
    BIN_LAND,
    BIN_LOR
} BinOp;

typedef enum { UN_PLUS, UN_MINUS, UN_NOT, UN_BITNOT } UnOp;

typedef enum {
    ASG_ASSIGN,
    ASG_ADD,
    ASG_SUB,
    ASG_MUL,
    ASG_DIV,
    ASG_MOD,
    ASG_SHL,
    ASG_SHR,
    ASG_AND,
    ASG_XOR,
    ASG_OR
} AssignOp;

typedef enum {
    IC_INT_PROM,     /* integer promotion */
    IC_USUAL_ARITH,  /* usual arithmetic conversion */
    IC_ARRAY_DECAY,  /* array to pointer */
    IC_FUNC_DECAY,   /* function to pointer */
    IC_LVALUE,       /* lvalue conversion (drops qualifiers) */
    IC_TO_BOOL,      /* conversion to _Bool */
    IC_PTR_CONV,     /* pointer conversion (void *, null pointer, qualifier add) */
    IC_ASSIGN,       /* conversion for assignment */
    IC_DEFAULT_ARG,  /* default argument promotion */
    IC_INT_TO_PTR,   /* integer to pointer (with a diagnostic) */
    IC_PTR_TO_INT,   /* pointer to integer (with a diagnostic) */
    IC_BITFIELD      /* bit-field read: extracts the value */
} ImplicitKind;

typedef enum {
    BUILTIN_VA_START,
    BUILTIN_VA_ARG,
    BUILTIN_VA_END,
    BUILTIN_VA_COPY,
    BUILTIN_INFF,
    BUILTIN_NANF,
    BUILTIN_HUGE_VAL
} BuiltinKind;

/* Result of constant expression evaluation. */
typedef struct ConstVal {
    enum { CV_NONE, CV_INT, CV_FLOAT, CV_ADDR } kind;
    union {
        struct {
            uint64_t bits;
            bool     is_unsigned;
        } i;
        double f;
        struct {
            const char *sym; /* symbol name, NULL for an absolute address */
            int64_t     off;
        } addr;
    } v;
} ConstVal;

struct Expr {
    ExprKind kind;
    SrcLoc   loc;
    Type    *type;      /* set by sema */
    bool     is_lvalue; /* set by sema */
    ConstVal cv;        /* set by sema when the expression is constant */
    bool     checked;   /* sema has processed this node */
    void    *cg;        /* back-end data */
    union {
        struct {
            Decl *decl;
        } ident;
        struct {
            uint64_t bits; /* integer value, or IEEE-754 bits for floats */
        } num;
        struct {
            int64_t value;
        } chr;
        struct {
            const char *data;
            uint32_t    len;
            bool        wide;
            const char *label; /* assigned by sema */
        } str;
        struct {
            Expr *inner;
        } paren;
        struct {
            Expr  *callee;
            Expr **args;
            size_t nargs;
        } call;
        struct {
            BinOp op;
            Expr *lhs;
            Expr *rhs;
        } bin;
        struct {
            UnOp  op;
            Expr *operand;
        } un;
        struct {
            bool  is_inc;
            bool  is_prefix;
            Expr *operand;
        } postfix;
        struct {
            AssignOp op;
            Expr    *lhs;
            Expr    *rhs;
        } assign;
        struct {
            Expr *cond;
            Expr *then_;
            Expr *else_;
        } cond;
        struct {
            Type *ty;
            Expr *operand;
        } cast;
        struct {
            ImplicitKind ik;
            Expr        *operand;
        } imp;
        struct {
            Expr       *base;
            const char *name;
            Field      *field; /* resolved by sema */
            bool        is_arrow;
        } member;
        struct {
            Expr *base;
            Expr *index;
        } sub;
        struct {
            Type *ty;     /* sizeof(type) when operand is NULL */
            Expr *operand;
        } szof;
        struct {
            Type *ty;
            Init *init;
            Decl *decl; /* synthetic object for an automatic compound literal */
        } clit;
        struct {
            Expr *operand; /* EX_ADDR and EX_DEREF */
        } addr;
        struct {
            Expr *lhs;
            Expr *rhs;
        } comma;
        struct {
            BuiltinKind kind;
            Expr       *ap;       /* va_list expression */
            Type       *arg_type; /* va_arg type */
            Expr       *src;      /* va_copy source */
        } builtin;
    } u;
};

typedef enum {
    ST_COMPOUND,
    ST_EXPR,
    ST_IF,
    ST_WHILE,
    ST_DO,
    ST_FOR,
    ST_SWITCH,
    ST_CASE,
    ST_DEFAULT,
    ST_LABEL,
    ST_GOTO,
    ST_BREAK,
    ST_CONTINUE,
    ST_RETURN,
    ST_NULL,
    ST_DECL,
    ST_POISON
} StmtKind;

typedef struct Stmt Stmt;

typedef struct CaseLabel {
    int64_t           value;      /* set by sema */
    Expr             *value_expr; /* NULL for default */
    bool              is_default;
    SrcLoc            loc;
    Stmt             *stmt;
    int               ir_block;   /* block assigned by the IR builder */
    struct CaseLabel *next;
} CaseLabel;

struct Stmt {
    StmtKind kind;
    SrcLoc   loc;
    union {
        struct {
            Stmt **items;
            size_t n;
        } compound;
        struct {
            Expr *e;
        } expr;
        struct {
            Expr *cond;
            Stmt *then_;
            Stmt *else_;
        } if_;
        struct {
            Expr *cond;
            Stmt *body;
        } loop;
        struct {
            Stmt *init; /* ST_EXPR, ST_DECL or NULL */
            Expr *cond;
            Expr *step;
            Stmt *body;
        } for_;
        struct {
            Expr      *cond;
            Stmt      *body;
            CaseLabel *cases;
            CaseLabel *default_;
        } switch_;
        struct {
            int64_t value;
            Expr   *value_expr;
            Stmt   *stmt;
            int     ir_block;
        } case_;
        struct {
            Stmt *stmt;
            int   ir_block;
        } default_;
        struct {
            const char *name;
            Stmt       *stmt;
        } label;
        struct {
            const char *name;
        } goto_;
        struct {
            Expr *value;
        } ret;
        struct {
            Decl **decls;
            size_t n;
        } decl;
    } u;
};

typedef enum {
    DK_VAR,
    DK_FUNC,
    DK_TYPEDEF,
    DK_PARAM,
    DK_ENUM_CONST,
    DK_BUILTIN_TYPE
} DeclKind;

typedef enum { SC_NONE, SC_TYPEDEF, SC_EXTERN, SC_STATIC, SC_AUTO, SC_REGISTER } StorageClass;
typedef enum { LK_NONE, LK_INTERNAL, LK_EXTERNAL } Linkage;

struct Decl {
    DeclKind     kind;
    SrcLoc       loc;
    const char  *name;
    Type        *type;
    StorageClass sc;
    Linkage      linkage;
    bool         is_inline;
    bool         is_tentative; /* file-scope object without an initializer */
    bool         is_definition; /* has an initializer or a body */
    bool         is_param;
    bool         is_used;
    bool         has_body;
    bool         is_builtin;   /* compiler-provided declaration */
    bool         all_inline;   /* every file-scope declaration is inline without extern */
    bool         saw_extern;   /* some declaration used extern */
    bool         saw_non_inline; /* some declaration was not inline */
    bool         is_flexible;  /* tentative definition completed later */
    bool         is_global;   /* file scope, or extern at block scope */
    Init        *init;
    Stmt        *body;
    Vec          params;       /* Decl * (DK_PARAM) of a function definition */
    Decl        *next;         /* next declaration in the same scope */
    int64_t      enum_value;
    int          ir_slot;      /* IR stack slot, -1 when unassigned */
    void        *cg;           /* initializer plan */
};

/* ---- initializers ---- */

typedef struct Designator {
    enum { DESG_INDEX, DESG_MEMBER } kind;
    Expr              *index_expr; /* DESG_INDEX: evaluated by sema */
    const char        *field;      /* DESG_MEMBER */
    struct Designator *next;
} Designator;

typedef struct InitItem {
    Designator *desig; /* NULL when the initializer is positional */
    Init       *init;
    SrcLoc      loc;
} InitItem;

struct Init {
    enum { IK_EXPR, IK_LIST, IK_STRING } kind;
    SrcLoc loc;
    union {
        Expr *expr;
        struct {
            InitItem *items;
            size_t    n;
        } list;
        struct {
            const char *data;
            uint32_t    len;
            bool        wide;
            const char *label; /* assigned by sema */
        } str;
    } u;
};

struct Scope;

typedef struct TranslationUnit {
    struct Scope *file_scope; /* holds every file-scope declaration, in order */
    Vec          tags;        /* Type *: record and enum definitions, in order */
    Vec          strings;     /* Expr *: string literals, for the back end */
} TranslationUnit;

/* Node constructors. All memory comes from the arena. */
Expr *ast_expr(Arena *a, ExprKind kind, SrcLoc loc);
Stmt *ast_stmt(Arena *a, StmtKind kind, SrcLoc loc);
Decl *ast_decl(Arena *a, DeclKind kind, const char *name, Type *type, SrcLoc loc);
Init *ast_init_expr(Arena *a, Expr *e, SrcLoc loc);
Init *ast_init_list(Arena *a, SrcLoc loc);
Init *ast_init_string(Arena *a, const char *data, uint32_t len, bool wide, SrcLoc loc);

const char *ast_binop_str(BinOp op);
const char *ast_unop_str(UnOp op);
const char *ast_assignop_str(AssignOp op);

#endif /* NCC_AST_AST_H */
