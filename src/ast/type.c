#include "ast/type.h"

#include <string.h>

#include "util/strbuf.h"

static Type basic_types[TY_LDOUBLE + 1] = {
    [TY_VOID] = { .kind = TY_VOID },       [TY_BOOL] = { .kind = TY_BOOL },
    [TY_CHAR] = { .kind = TY_CHAR },       [TY_SCHAR] = { .kind = TY_SCHAR },
    [TY_UCHAR] = { .kind = TY_UCHAR },     [TY_SHORT] = { .kind = TY_SHORT },
    [TY_USHORT] = { .kind = TY_USHORT },   [TY_INT] = { .kind = TY_INT },
    [TY_UINT] = { .kind = TY_UINT },       [TY_LONG] = { .kind = TY_LONG },
    [TY_ULONG] = { .kind = TY_ULONG },     [TY_LLONG] = { .kind = TY_LLONG },
    [TY_ULLONG] = { .kind = TY_ULLONG },   [TY_FLOAT] = { .kind = TY_FLOAT },
    [TY_DOUBLE] = { .kind = TY_DOUBLE },   [TY_LDOUBLE] = { .kind = TY_LDOUBLE },
};

Type *ty_basic(TypeKind kind)
{
    return &basic_types[kind];
}

Type *ty_qualified(Arena *a, Type *base, unsigned quals)
{
    if (ty_quals(base) == quals)
        return base;
    if (quals == 0 && base->kind <= TY_LDOUBLE)
        return ty_basic(base->kind);
    Type *t;
    if (base->kind == TY_ARRAY || base->kind == TY_VLA) {
        /* The qualifiers of an array are those of its element type. */
        t = (Type *)arena_alloc(a, sizeof(Type), 8);
        *t = *base;
        t->base = ty_qualified(a, base->base, quals);
        return t;
    }
    t = (Type *)arena_alloc(a, sizeof(Type), 8);
    *t = *base;
    t->quals = quals;
    return t;
}

Type *ty_pointer(Arena *a, Type *base)
{
    Type *t = (Type *)arena_alloc(a, sizeof(Type), 8);
    t->kind = TY_PTR;
    t->base = base;
    return t;
}

Type *ty_array(Arena *a, Type *base, uint64_t len)
{
    Type *t = (Type *)arena_alloc(a, sizeof(Type), 8);
    t->kind = TY_ARRAY;
    t->base = base;
    t->len = len;
    return t;
}

Type *ty_vla(Arena *a, Type *base, Expr *len)
{
    Type *t = (Type *)arena_alloc(a, sizeof(Type), 8);
    t->kind = TY_VLA;
    t->base = base;
    t->vla_len = len;
    return t;
}

Type *ty_func(Arena *a, Type *ret, Param *params, unsigned flags)
{
    Type *t = (Type *)arena_alloc(a, sizeof(Type), 8);
    t->kind = TY_FUNC;
    t->base = ret;
    t->params = params;
    t->fn_flags = flags;
    return t;
}

Type *ty_record(Arena *a, TypeKind kind, Record *rec)
{
    Type *t = (Type *)arena_alloc(a, sizeof(Type), 8);
    t->kind = kind;
    t->rec = rec;
    return t;
}

Type *ty_enum(Arena *a, Enum *en)
{
    Type *t = (Type *)arena_alloc(a, sizeof(Type), 8);
    t->kind = TY_ENUM;
    t->en = en;
    return t;
}

unsigned ty_quals(const Type *t)
{
    if (t->kind == TY_ARRAY || t->kind == TY_VLA)
        return ty_quals(t->base);
    return t->quals;
}

Type *ty_unqual(Arena *a, Type *t)
{
    return ty_qualified(a, t, 0);
}

bool ty_is_integer(const Type *t)
{
    switch (t->kind) {
    case TY_BOOL:
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
    case TY_SHORT:
    case TY_USHORT:
    case TY_INT:
    case TY_UINT:
    case TY_LONG:
    case TY_ULONG:
    case TY_LLONG:
    case TY_ULLONG:
    case TY_ENUM:
        return true;
    default:
        return false;
    }
}

bool ty_is_floating(const Type *t)
{
    return t->kind == TY_FLOAT || t->kind == TY_DOUBLE || t->kind == TY_LDOUBLE;
}

bool ty_is_arithmetic(const Type *t)
{
    return ty_is_integer(t) || ty_is_floating(t);
}

bool ty_is_pointer(const Type *t)
{
    return t->kind == TY_PTR;
}

bool ty_is_scalar(const Type *t)
{
    return ty_is_arithmetic(t) || ty_is_pointer(t);
}

bool ty_is_record(const Type *t)
{
    return t->kind == TY_STRUCT || t->kind == TY_UNION;
}

bool ty_is_array(const Type *t)
{
    return t->kind == TY_ARRAY || t->kind == TY_VLA;
}

bool ty_is_func(const Type *t)
{
    return t->kind == TY_FUNC;
}

bool ty_is_void(const Type *t)
{
    return t->kind == TY_VOID;
}

bool ty_is_vla(const Type *t)
{
    return t->kind == TY_VLA;
}

bool ty_is_variably_modified(const Type *t)
{
    for (; t; t = t->base) {
        if (t->kind == TY_VLA)
            return true;
        if (t->kind != TY_PTR && t->kind != TY_ARRAY)
            return false;
    }
    return false;
}

bool ty_is_signed(const Type *t)
{
    switch (t->kind) {
    case TY_BOOL:
    case TY_UCHAR:
    case TY_USHORT:
    case TY_UINT:
    case TY_ULONG:
    case TY_ULLONG:
        return false;
    case TY_CHAR:
        return true; /* char is signed on this target */
    default:
        return true;
    }
}

bool ty_is_complete(const Type *t)
{
    switch (t->kind) {
    case TY_VOID:
    case TY_FUNC:
        return false;
    case TY_ARRAY:
        return t->len != 0 && ty_is_complete(t->base);
    case TY_VLA:
        return ty_is_complete(t->base);
    case TY_STRUCT:
    case TY_UNION:
        return t->rec->complete;
    case TY_ENUM:
        return t->en->complete;
    default:
        return true;
    }
}

bool ty_is_char(const Type *t)
{
    return t->kind == TY_CHAR || t->kind == TY_SCHAR || t->kind == TY_UCHAR;
}

bool ty_is_bool(const Type *t)
{
    return t->kind == TY_BOOL;
}

bool ty_is_bitfield_type(const Type *t)
{
    switch (t->kind) {
    case TY_BOOL:
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
    case TY_SHORT:
    case TY_USHORT:
    case TY_INT:
    case TY_UINT:
    case TY_LONG:
    case TY_ULONG:
    case TY_LLONG:
    case TY_ULLONG:
        return true;
    default:
        return false;
    }
}

unsigned ty_rank(const Type *t)
{
    switch (t->kind) {
    case TY_BOOL:
        return 1;
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
        return 2;
    case TY_SHORT:
    case TY_USHORT:
        return 3;
    case TY_INT:
    case TY_UINT:
    case TY_ENUM:
        return 4;
    case TY_LONG:
    case TY_ULONG:
        return 5;
    case TY_LLONG:
    case TY_ULLONG:
        return 6;
    default:
        return 0;
    }
}

uint64_t ty_size(const Type *t)
{
    switch (t->kind) {
    case TY_VOID:
        return 0;
    case TY_BOOL:
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
        return 1;
    case TY_SHORT:
    case TY_USHORT:
        return 2;
    case TY_INT:
    case TY_UINT:
    case TY_FLOAT:
        return 4;
    case TY_LONG:
    case TY_ULONG:
    case TY_LLONG:
    case TY_ULLONG:
    case TY_DOUBLE:
    case TY_LDOUBLE:
    case TY_PTR:
        return 8;
    case TY_ENUM:
        return 4;
    case TY_ARRAY:
        return t->len * ty_size(t->base);
    case TY_VLA:
        return 0; /* known only at run time */
    case TY_FUNC:
        return 1;
    case TY_STRUCT:
    case TY_UNION:
        return t->rec->complete ? t->rec->size : 0;
    }
    return 0;
}

unsigned ty_align(const Type *t)
{
    switch (t->kind) {
    case TY_VOID:
        return 1;
    case TY_BOOL:
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
        return 1;
    case TY_SHORT:
    case TY_USHORT:
        return 2;
    case TY_INT:
    case TY_UINT:
    case TY_FLOAT:
    case TY_ENUM:
        return 4;
    case TY_LONG:
    case TY_ULONG:
    case TY_LLONG:
    case TY_ULLONG:
    case TY_DOUBLE:
    case TY_LDOUBLE:
    case TY_PTR:
        return 8;
    case TY_ARRAY:
    case TY_VLA:
        return ty_align(t->base);
    case TY_FUNC:
        return 1;
    case TY_STRUCT:
    case TY_UNION:
        return t->rec->complete && t->rec->align ? t->rec->align : 1;
    }
    return 1;
}

static uint64_t round_up(uint64_t v, uint64_t align)
{
    return (v + align - 1) & ~(align - 1);
}

void ty_layout_record(Record *rec, Arena *arena)
{
    (void)arena;
    if (rec->laid_out || !rec->complete)
        return;
    if (rec->is_union) {
        /* Every member starts at offset zero; the size is the largest one. */
        uint64_t size = 0;
        unsigned align = 1;
        for (Field *f = rec->fields; f; f = f->next) {
            unsigned falign = ty_align(f->type);
            uint64_t fsize = ty_size(f->type);
            f->offset = 0;
            f->bit_off = 0;
            if (f->is_bitfield && f->bit_width)
                fsize = (f->bit_width + 7) / 8;
            if (fsize > size)
                size = fsize;
            if (falign > align)
                align = falign;
        }
        rec->align = align;
        rec->size = round_up(size, align);
        rec->laid_out = true;
        return;
    }
    uint64_t bit_pos = 0;
    unsigned align = 1;
    for (Field *f = rec->fields; f; f = f->next) {
        unsigned falign = ty_align(f->type);
        uint64_t fsize = ty_size(f->type);
        if (f->is_bitfield) {
            unsigned unit_bits = (unsigned)(fsize * 8);
            if (f->bit_width == 0) {
                bit_pos = round_up(bit_pos, unit_bits);
                if (falign > align)
                    align = falign;
                f->offset = bit_pos / 8;
                f->bit_off = 0;
                continue;
            }
            if ((bit_pos % unit_bits) + f->bit_width > unit_bits)
                bit_pos = round_up(bit_pos, unit_bits);
            f->offset = (bit_pos / unit_bits) * fsize;
            f->bit_off = (unsigned)(bit_pos - f->offset * 8);
            bit_pos += f->bit_width;
            if (falign > align)
                align = falign;
        } else {
            bit_pos = round_up(bit_pos, (uint64_t)falign * 8);
            f->offset = bit_pos / 8;
            f->bit_off = 0;
            bit_pos += fsize * 8;
            if (falign > align)
                align = falign;
        }
    }
    rec->align = align;
    rec->size = round_up((bit_pos + 7) / 8, align);
    rec->laid_out = true;
}

bool ty_same(const Type *a, const Type *b)
{
    if (a == b)
        return true;
    if (a->kind != b->kind || ty_quals(a) != ty_quals(b))
        return false;
    switch (a->kind) {
    case TY_PTR:
        return ty_same(a->base, b->base);
    case TY_ARRAY:
        return a->len == b->len && ty_same(a->base, b->base);
    case TY_STRUCT:
    case TY_UNION:
        return a->rec == b->rec;
    case TY_ENUM:
        return a->en == b->en;
    default:
        return true;
    }
}

/* Default argument promotions applied to a parameter type. */
static Type *promoted_param_type(Arena *a, Type *t)
{
    if (t->kind == TY_FLOAT)
        return ty_basic(TY_DOUBLE);
    if (ty_is_integer(t) && ty_rank(t) < ty_rank(ty_basic(TY_INT))) {
        if (t->kind == TY_BOOL || t->kind == TY_CHAR || t->kind == TY_SCHAR ||
            t->kind == TY_UCHAR || t->kind == TY_SHORT || t->kind == TY_USHORT)
            return ty_basic(TY_INT);
    }
    (void)a;
    return t;
}

bool ty_compatible(const Type *a, const Type *b)
{
    if (a == b)
        return true;
    if (a->kind != b->kind) {
        /* An enumerated type is compatible with its underlying type. */
        if (a->kind == TY_ENUM && b->kind == TY_INT)
            return true;
        if (b->kind == TY_ENUM && a->kind == TY_INT)
            return true;
        return false;
    }
    if (ty_quals(a) != ty_quals(b))
        return false;
    switch (a->kind) {
    case TY_PTR:
        return ty_compatible(a->base, b->base);
    case TY_ARRAY:
        if (!ty_compatible(a->base, b->base))
            return false;
        if (a->len == 0 || b->len == 0)
            return true;
        return a->len == b->len;
    case TY_VLA:
        return ty_compatible(a->base, b->base);
    case TY_FUNC: {
        if (!ty_compatible(a->base, b->base))
            return false;
        bool pa = (a->fn_flags & FN_PROTOTYPE) != 0;
        bool pb = (b->fn_flags & FN_PROTOTYPE) != 0;
        if (!pa || !pb) {
            /* One is unprototyped: compatible when the prototype is not
               variadic and its parameters survive the default argument
               promotions. */
            const Type *proto = pa ? a : b;
            if (pa == pb)
                return true;
            if (proto->fn_flags & FN_VARIADIC)
                return false;
            for (Param *p = proto->params; p; p = p->next) {
                Type *pt = p->type;
                if (ty_is_array(pt) || ty_is_func(pt))
                    return false;
                if (!ty_compatible(pt, promoted_param_type(NULL, pt)))
                    return false;
            }
            return true;
        }
        if ((a->fn_flags & FN_VARIADIC) != (b->fn_flags & FN_VARIADIC))
            return false;
        Param *x = a->params;
        Param *y = b->params;
        for (; x && y; x = x->next, y = y->next)
            if (!ty_compatible(x->type, y->type))
                return false;
        return x == NULL && y == NULL;
    }
    case TY_STRUCT:
    case TY_UNION:
        return a->rec == b->rec;
    case TY_ENUM:
        return a->en == b->en;
    default:
        return true;
    }
}

Type *ty_composite(Arena *a, Type *x, Type *y)
{
    if (x == y)
        return x;
    if (!ty_compatible(x, y))
        return x;
    switch (x->kind) {
    case TY_ARRAY: {
        Type *base = ty_composite(a, x->base, y->base);
        uint64_t len = x->len ? x->len : y->len;
        if (base == x->base && len == x->len)
            return x;
        return ty_array(a, base, len);
    }
    case TY_PTR: {
        Type *base = ty_composite(a, x->base, y->base);
        if (base == x->base)
            return x;
        Type *t = ty_pointer(a, base);
        t->quals = x->quals;
        return t;
    }
    case TY_FUNC: {
        bool px = (x->fn_flags & FN_PROTOTYPE) != 0;
        bool py = (y->fn_flags & FN_PROTOTYPE) != 0;
        if (px != py)
            return px ? x : y;
        if (!px)
            return x;
        Type *ret = ty_composite(a, x->base, y->base);
        Param *params = NULL;
        Param *tail = NULL;
        Param *p = x->params;
        Param *q = y->params;
        for (; p && q; p = p->next, q = q->next) {
            Param *n = (Param *)arena_alloc(a, sizeof(Param), 8);
            n->name = p->name ? p->name : q->name;
            n->type = ty_composite(a, p->type, q->type);
            n->loc = p->loc;
            if (tail)
                tail->next = n;
            else
                params = n;
            tail = n;
        }
        unsigned flags = (x->fn_flags & FN_VARIADIC) | FN_PROTOTYPE;
        return ty_func(a, ret, params, flags);
    }
    default:
        return x;
    }
}

Param *ty_param_append(Arena *a, Param *list, const char *name, Type *type, SrcLoc loc)
{
    Param *p = (Param *)arena_alloc(a, sizeof(Param), 8);
    p->name = name;
    p->type = type;
    p->loc = loc;
    if (!list)
        return p;
    Param *tail = list;
    while (tail->next)
        tail = tail->next;
    tail->next = p;
    return list;
}

Field *ty_field_find(const Record *rec, const char *name)
{
    for (Field *f = rec->fields; f; f = f->next)
        if (f->name && strcmp(f->name, name) == 0)
            return f;
    return NULL;
}

/* ---- printing ---- */

static const char *basic_name(TypeKind k)
{
    switch (k) {
    case TY_VOID:
        return "void";
    case TY_BOOL:
        return "_Bool";
    case TY_CHAR:
        return "char";
    case TY_SCHAR:
        return "signed char";
    case TY_UCHAR:
        return "unsigned char";
    case TY_SHORT:
        return "short";
    case TY_USHORT:
        return "unsigned short";
    case TY_INT:
        return "int";
    case TY_UINT:
        return "unsigned int";
    case TY_LONG:
        return "long";
    case TY_ULONG:
        return "unsigned long";
    case TY_LLONG:
        return "long long";
    case TY_ULLONG:
        return "unsigned long long";
    case TY_FLOAT:
        return "float";
    case TY_DOUBLE:
        return "double";
    case TY_LDOUBLE:
        return "long double";
    default:
        return "?";
    }
}

static void ty_str_into(StrBuf *sb, Arena *a, const Type *t, const char *inner,
                        bool inner_is_ptr);

static void ty_str_params(StrBuf *sb, Arena *a, const Type *t)
{
    sb_putc(sb, '(');
    if (!(t->fn_flags & FN_PROTOTYPE)) {
        if (t->fn_flags & FN_ID_LIST)
            sb_puts(sb, "...");
        else
            sb_puts(sb, "");
    } else if (!t->params) {
        sb_puts(sb, "void");
    } else {
        bool first = true;
        for (Param *p = t->params; p; p = p->next) {
            if (!first)
                sb_puts(sb, ", ");
            first = false;
            ty_str_into(sb, a, p->type, "", false);
        }
        if (t->fn_flags & FN_VARIADIC)
            sb_puts(sb, ", ...");
    }
    sb_putc(sb, ')');
}

static void ty_str_into(StrBuf *sb, Arena *a, const Type *t, const char *inner,
                        bool inner_is_ptr)
{
    switch (t->kind) {
    case TY_PTR: {
        char *joined = arena_printf(a, "*%s%s%s", t->quals & Q_CONST ? " const" : "",
                                    t->quals & Q_VOLATILE ? " volatile" : "", inner);
        ty_str_into(sb, a, t->base, joined, true);
        return;
    }
    case TY_ARRAY:
    case TY_VLA: {
        char *suffix;
        if (t->kind == TY_VLA)
            suffix = arena_printf(a, "[*]");
        else if (t->len == 0)
            suffix = arena_printf(a, "[]");
        else
            suffix = arena_printf(a, "[%llu]", (unsigned long long)t->len);
        char *joined;
        if (inner_is_ptr)
            joined = arena_printf(a, "(%s)%s", inner, suffix);
        else
            joined = arena_printf(a, "%s%s", inner, suffix);
        ty_str_into(sb, a, t->base, joined, false);
        return;
    }
    case TY_FUNC: {
        StrBuf params;
        sb_init(&params, a);
        ty_str_params(&params, a, t);
        char *joined;
        if (inner_is_ptr)
            joined = arena_printf(a, "(%s)%s", inner, sb_str(&params));
        else
            joined = arena_printf(a, "%s%s", inner, sb_str(&params));
        ty_str_into(sb, a, t->base, joined, false);
        return;
    }
    case TY_STRUCT:
    case TY_UNION: {
        const char *kw = t->kind == TY_STRUCT ? "struct" : "union";
        const char *tag = t->rec->tag ? t->rec->tag : "<anonymous>";
        if (inner[0])
            sb_printf(sb, "%s %s %s", kw, tag, inner);
        else
            sb_printf(sb, "%s %s", kw, tag);
        return;
    }
    case TY_ENUM: {
        const char *tag = t->en->tag ? t->en->tag : "<anonymous>";
        if (inner[0])
            sb_printf(sb, "enum %s %s", tag, inner);
        else
            sb_printf(sb, "enum %s", tag);
        return;
    }
    default: {
        const char *name = basic_name(t->kind);
        if (inner[0])
            sb_printf(sb, "%s%s%s %s", t->quals & Q_CONST ? "const " : "",
                      t->quals & Q_VOLATILE ? "volatile " : "", name, inner);
        else
            sb_printf(sb, "%s%s%s", t->quals & Q_CONST ? "const " : "",
                      t->quals & Q_VOLATILE ? "volatile " : "", name);
        return;
    }
    }
}

const char *ty_str(const Type *t, Arena *arena)
{
    StrBuf sb;
    sb_init(&sb, arena);
    ty_str_into(&sb, arena, t, "", false);
    return sb_take(&sb);
}
