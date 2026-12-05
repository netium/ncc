/* Type representation, layout, compatibility and printing. */
#ifndef NCC_AST_TYPE_H
#define NCC_AST_TYPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "diag/source.h"
#include "util/arena.h"
#include "util/vec.h"

typedef enum {
    TY_VOID,
    TY_BOOL,
    TY_CHAR,
    TY_SCHAR,
    TY_UCHAR,
    TY_SHORT,
    TY_USHORT,
    TY_INT,
    TY_UINT,
    TY_LONG,
    TY_ULONG,
    TY_LLONG,
    TY_ULLONG,
    TY_FLOAT,
    TY_DOUBLE,
    TY_LDOUBLE,
    TY_ENUM,
    TY_PTR,
    TY_ARRAY,
    TY_VLA,
    TY_FUNC,
    TY_STRUCT,
    TY_UNION
} TypeKind;

enum { Q_CONST = 1, Q_VOLATILE = 2, Q_RESTRICT = 4 };
enum { FN_PROTOTYPE = 1, FN_VARIADIC = 2, FN_ID_LIST = 4 };

typedef struct Type Type;
typedef struct Expr Expr;
typedef struct Decl Decl;
typedef struct Init Init;

typedef struct Param {
    const char   *name; /* NULL in an abstract declarator */
    Type         *type;
    SrcLoc        loc;
    struct Param *next;
} Param;

typedef struct Field {
    const char   *name;      /* NULL for an unnamed bit-field */
    Type         *type;      /* declared type */
    uint64_t      offset;    /* byte offset of the storage unit */
    unsigned      bit_off;   /* bit offset within the storage unit */
    bool          is_bitfield;
    unsigned      bit_width; /* set by sema */
    Expr         *bit_width_expr; /* width expression, resolved by sema */
    bool          is_flexible; /* flexible array member */
    SrcLoc        loc;
    struct Field *next;
} Field;

typedef struct Record {
    const char *tag; /* NULL when anonymous */
    Field      *fields;
    uint64_t    size;
    unsigned    align;
    bool        is_union;
    bool        complete;
    bool        laid_out;
    bool        in_layout; /* layout is in progress: stop recursive references */
    SrcLoc      loc;
} Record;

typedef struct EnumConst {
    const char       *name;
    int64_t           value;
    SrcLoc            loc;
    Decl             *decl; /* the DK_ENUM_CONST declaration */
    struct EnumConst *next;
} EnumConst;

typedef struct Enum {
    const char *tag; /* NULL when anonymous */
    EnumConst  *consts;
    bool        complete;
    bool        resolved; /* sema has computed the constant values */
    SrcLoc      loc;
} Enum;

struct Type {
    TypeKind kind;
    unsigned quals;   /* Q_*; for arrays the element's qualifiers */
    Type    *base;    /* pointee, element or return type */
    uint64_t len;     /* TY_ARRAY length; 0 when incomplete */
    Expr    *array_len_expr; /* TY_ARRAY: size expression, resolved by sema */
    unsigned array_quals;    /* qualifiers written inside [] */
    bool     array_static;   /* 'static' written inside [] */
    Expr    *vla_len; /* TY_VLA: element count expression; NULL for [*] */
    Expr    *vla_size; /* TY_VLA: total byte size, filled by sema */
    Param   *params;  /* TY_FUNC */
    unsigned fn_flags; /* FN_* */
    Vec      param_decls; /* TY_FUNC: Decl * of the named parameters */
    Record  *rec;     /* TY_STRUCT, TY_UNION */
    Enum    *en;      /* TY_ENUM */
};

/* Unqualified basic types are static and shared. */
Type *ty_basic(TypeKind kind);
Type *ty_qualified(Arena *a, Type *base, unsigned quals);
Type *ty_pointer(Arena *a, Type *base);
Type *ty_array(Arena *a, Type *base, uint64_t len);
Type *ty_vla(Arena *a, Type *base, Expr *len);
Type *ty_func(Arena *a, Type *ret, Param *params, unsigned flags);
Type *ty_record(Arena *a, TypeKind kind, Record *rec);
Type *ty_enum(Arena *a, Enum *en);

/* Qualifiers of a type; for arrays, those of the element type. */
unsigned ty_quals(const Type *t);
Type    *ty_unqual(Arena *a, Type *t);

bool ty_is_integer(const Type *t);
bool ty_is_floating(const Type *t);
bool ty_is_arithmetic(const Type *t);
bool ty_is_pointer(const Type *t);
bool ty_is_scalar(const Type *t);
bool ty_is_record(const Type *t);
bool ty_is_array(const Type *t);
bool ty_is_func(const Type *t);
bool ty_is_void(const Type *t);
bool ty_is_vla(const Type *t);
bool ty_is_variably_modified(const Type *t);
bool ty_is_signed(const Type *t);
bool ty_is_complete(const Type *t);
bool ty_is_char(const Type *t);
bool ty_is_bool(const Type *t);
bool ty_is_bitfield_type(const Type *t);

/* Integer conversion rank (C99 6.3.1.1). */
unsigned ty_rank(const Type *t);

uint64_t ty_size(const Type *t);
unsigned ty_align(const Type *t);

/* Compatibility (C99 6.2.7) and composite types. */
bool  ty_compatible(const Type *a, const Type *b);
Type *ty_composite(Arena *a, Type *x, Type *y);

/* True when both types are the same type with the same qualifiers. */
bool ty_same(const Type *a, const Type *b);

/* Human-readable form, for diagnostics. */
const char *ty_str(const Type *t, Arena *arena);

/* Computes member offsets, size and alignment of a complete record. */
void ty_layout_record(Record *rec, Arena *arena);

Param *ty_param_append(Arena *a, Param *list, const char *name, Type *type, SrcLoc loc);
Field *ty_field_find(const Record *rec, const char *name);

#endif /* NCC_AST_TYPE_H */
