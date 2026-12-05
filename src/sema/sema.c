#include "sema/sema.h"

#include <string.h>

#include "parse/scope.h" 

static Expr *check_expr(Sema *s, Expr *e);
static void check_stmt(Sema *s, Stmt *st);
static void check_decl(Sema *s, Decl *d, bool file_scope);
static void layout_record(Sema *s, Record *rec);

/* ---- helpers ---- */

static Type *ty_size_t(Sema *s)
{
    (void)s;
    return ty_basic(TY_ULONG);
}

static Type *ty_ptrdiff_t(Sema *s)
{
    (void)s;
    return ty_basic(TY_LONG);
}

static Expr *make_implicit(Sema *s, Expr *e, Type *to, ImplicitKind ik)
{
    Expr *n = ast_expr(s->arena, EX_IMPLICIT, e->loc);
    n->u.imp.ik = ik;
    n->u.imp.operand = e;
    n->type = to;
    n->is_lvalue = false;
    n->checked = true;
    return n;
}

static Expr *decay(Sema *s, Expr *e)
{
    if (ty_is_array(e->type))
        return make_implicit(s, e, ty_pointer(s->arena, e->type->base), IC_ARRAY_DECAY);
    if (ty_is_func(e->type))
        return make_implicit(s, e, ty_pointer(s->arena, e->type), IC_FUNC_DECAY);
    return e;
}

static Expr *lvalue_conv(Sema *s, Expr *e)
{
    if (e->is_lvalue && ty_quals(e->type) != 0)
        return make_implicit(s, e, ty_unqual(s->arena, e->type), IC_LVALUE);
    return e;
}

static Expr *int_promote(Sema *s, Expr *e)
{
    if (ty_is_integer(e->type) && ty_rank(e->type) < ty_rank(ty_basic(TY_INT)))
        return make_implicit(s, e, ty_basic(TY_INT), IC_INT_PROM);
    return e;
}

static Type *promote_type(Type *t)
{
    if (ty_is_integer(t) && ty_rank(t) < ty_rank(ty_basic(TY_INT)))
        return ty_basic(TY_INT);
    return t;
}

static Type *unsigned_version(Type *t)
{
    switch (t->kind) {
    case TY_INT:
        return ty_basic(TY_UINT);
    case TY_LONG:
        return ty_basic(TY_ULONG);
    case TY_LLONG:
        return ty_basic(TY_ULLONG);
    case TY_SHORT:
        return ty_basic(TY_USHORT);
    case TY_CHAR:
    case TY_SCHAR:
        return ty_basic(TY_UCHAR);
    default:
        return t;
    }
}

/* Usual arithmetic conversions (C99 6.3.1.8). */
static Type *usual_arith(Type *a, Type *b)
{
    if (a->kind == TY_LDOUBLE || b->kind == TY_LDOUBLE)
        return ty_basic(TY_LDOUBLE);
    if (a->kind == TY_DOUBLE || b->kind == TY_DOUBLE)
        return ty_basic(TY_DOUBLE);
    if (a->kind == TY_FLOAT || b->kind == TY_FLOAT)
        return ty_basic(TY_FLOAT);
    a = promote_type(a);
    b = promote_type(b);
    if (a == b)
        return a;
    bool sa = ty_is_signed(a), sb = ty_is_signed(b);
    unsigned ra = ty_rank(a), rb = ty_rank(b);
    if (sa == sb)
        return ra >= rb ? a : b;
    Type *uns = sa ? b : a;
    Type *sgn = sa ? a : b;
    unsigned ru = ty_rank(uns), rs = ty_rank(sgn);
    if (ru >= rs)
        return uns;
    if (ty_size(sgn) > ty_size(uns))
        return sgn;
    return unsigned_version(sgn);
}

static Expr *convert_to(Sema *s, Expr *e, Type *to, ImplicitKind ik)
{
    if (e->type == to)
        return e;
    return make_implicit(s, e, to, ik);
}

static Expr *scalar_operand(Sema *s, Expr *e)
{
    e = lvalue_conv(s, decay(s, e));
    if (!ty_is_scalar(e->type)) {
        diag_report(s->diag, ERR_BAD_OPERAND, e->loc, "this operator",
                    ty_str(e->type, s->arena));
        return make_implicit(s, e, ty_basic(TY_INT), IC_ASSIGN);
    }
    return e;
}

static bool is_null_pointer_constant(Sema *s, Expr *e)
{
    if (!ty_is_integer(e->type))
        return false;
    int64_t v = 0;
    return const_eval_int(s, e, &v) && v == 0;
}

/* Conversion for assignment and initialization (C99 6.5.16.1). */
static Expr *assign_conv(Sema *s, Expr *rhs, Type *lt, SrcLoc loc)
{
    Type *rt = rhs->type;
    if (ty_is_arithmetic(lt) && ty_is_arithmetic(rt)) {
        if (lt->kind == TY_BOOL)
            return make_implicit(s, rhs, lt, IC_TO_BOOL);
        Type *target = ty_unqual(s->arena, lt);
        if (ty_same(target, rhs->type))
            return rhs;
        return make_implicit(s, rhs, target, IC_ASSIGN);
    }
    if (ty_is_pointer(lt) && ty_is_pointer(rt)) {
        Type *lb = lt->base;
        Type *rb = rt->base;
        Type *lub = ty_unqual(s->arena, lb);
        Type *rub = ty_unqual(s->arena, rb);
        if (!ty_compatible(lub, rub) && !ty_is_void(lub) && !ty_is_void(rub)) {
            diag_report(s->diag, ERR_PTR_MISMATCH, loc, ty_str(lt, s->arena),
                        ty_str(rt, s->arena));
        } else if ((ty_quals(rb) & ~(unsigned)ty_quals(lb)) != 0) {
            diag_report(s->diag, ERR_PTR_MISMATCH, loc, ty_str(lt, s->arena),
                        ty_str(rt, s->arena));
        }
        return make_implicit(s, rhs, ty_unqual(s->arena, lt), IC_PTR_CONV);
    }
    if (ty_is_pointer(lt) && ty_is_integer(rt)) {
        if (!is_null_pointer_constant(s, rhs)) {
            diag_report(s->diag, ERR_INT_TO_PTR, loc);
            return make_implicit(s, rhs, ty_unqual(s->arena, lt), IC_INT_TO_PTR);
        }
        return make_implicit(s, rhs, ty_unqual(s->arena, lt), IC_PTR_CONV);
    }
    if (ty_is_integer(lt) && ty_is_pointer(rt)) {
        diag_report(s->diag, ERR_INT_TO_PTR, loc);
        return make_implicit(s, rhs, ty_unqual(s->arena, lt), IC_PTR_TO_INT);
    }
    if (ty_is_record(lt) && ty_is_record(rt) && ty_compatible(lt, rt))
        return rhs;
    if (ty_is_void(lt))
        return rhs;
    diag_report(s->diag, ERR_TYPE_MISMATCH, loc, ty_str(lt, s->arena),
                ty_str(rt, s->arena));
    return rhs;
}

static Expr *default_arg_promote(Sema *s, Expr *e)
{
    e = lvalue_conv(s, decay(s, e));
    if (e->type->kind == TY_FLOAT)
        return make_implicit(s, e, ty_basic(TY_DOUBLE), IC_DEFAULT_ARG);
    if (ty_is_integer(e->type) && ty_rank(e->type) < ty_rank(ty_basic(TY_INT)))
        return make_implicit(s, e, ty_basic(TY_INT), IC_DEFAULT_ARG);
    return e;
}

static bool is_modifiable_lvalue(Sema *s, Expr *e)
{
    if (!e->is_lvalue)
        return false;
    Type *t = e->type;
    if (ty_is_array(t) || !ty_is_complete(t))
        return false;
    if (ty_quals(t) & Q_CONST)
        return false;
    if (ty_is_record(t)) {
        /* A record with any const member is not modifiable. */
        for (Field *f = t->rec->fields; f; f = f->next) {
            if (ty_quals(f->type) & Q_CONST)
                return false;
            if (ty_is_record(f->type) && (ty_quals(f->type) & Q_CONST))
                return false;
        }
    }
    (void)s;
    return true;
}

static bool is_bitfield_expr(Expr *e)
{
    return e->kind == EX_MEMBER && e->u.member.field && e->u.member.field->is_bitfield;
}

/* ---- types ---- */

static void layout_record(Sema *s, Record *rec)
{
    if (!rec || rec->laid_out || rec->in_layout || !rec->complete)
        return;
    /* A record may refer to itself through a pointer; the flag stops the
       recursion. */
    rec->in_layout = true;
    for (Field *f = rec->fields; f; f = f->next) {
        sema_resolve_type(s, f->type);
        if (ty_is_variably_modified(f->type))
            diag_report(s->diag, ERR_FIELD_VLA, f->loc, f->name ? f->name : "<anonymous>");
        if (f->is_bitfield) {
            if (!ty_is_bitfield_type(f->type)) {
                diag_report(s->diag, ERR_BITFIELD_TYPE, f->loc);
                f->type = ty_basic(TY_INT);
            }
            int64_t w = 0;
            if (f->bit_width_expr) {
                f->bit_width_expr = check_expr(s, f->bit_width_expr);
                if (!const_eval_int(s, f->bit_width_expr, &w)) {
                    diag_report(s->diag, ERR_NOT_CONST, f->loc);
                    w = 0;
                }
                f->bit_width_expr = NULL;
            }
            uint64_t max = ty_size(f->type) * 8;
            if (w < 0 || (uint64_t)w > max) {
                diag_report(s->diag, ERR_BITFIELD_WIDTH, f->loc);
                w = 0;
            }
            if (w == 0 && f->name)
                diag_report(s->diag, ERR_BITFIELD_NAMED_ZERO, f->loc);
            f->bit_width = (unsigned)w;
        } else if (!f->is_flexible && !ty_is_complete(f->type)) {
            diag_report(s->diag, ERR_FIELD_INCOMPLETE, f->loc, ty_str(f->type, s->arena));
        }
    }
    ty_layout_record(rec, s->arena);
    rec->in_layout = false;
}

void sema_resolve_type(Sema *s, Type *t)
{
    if (!t)
        return;
    switch (t->kind) {
    case TY_PTR:
        sema_resolve_type(s, t->base);
        break;
    case TY_ARRAY:
        sema_resolve_type(s, t->base);
        if (t->array_len_expr) {
            Expr *len = check_expr(s, t->array_len_expr);
            t->array_len_expr = len;
            int64_t v = 0;
            if (const_eval_int(s, len, &v)) {
                if (v <= 0) {
                    diag_report(s->diag, ERR_ARRAY_SIZE, len->loc);
                    v = 1;
                }
                t->len = (uint64_t)v;
                t->array_len_expr = NULL;
            } else {
                /* Not an integer constant expression: a variable-length array. */
                t->kind = TY_VLA;
                t->vla_len = len;
            }
        }
        break;
    case TY_VLA:
        sema_resolve_type(s, t->base);
        if (t->vla_len)
            t->vla_len = check_expr(s, t->vla_len);
        break;
    case TY_FUNC:
        sema_resolve_type(s, t->base);
        for (Param *p = t->params; p; p = p->next)
            sema_resolve_type(s, p->type);
        break;
    case TY_STRUCT:
    case TY_UNION:
        layout_record(s, t->rec);
        break;
    default:
        break;
    }
}

Expr *sema_size_expr(Sema *s, Type *t, SrcLoc loc)
{
    Type *st = ty_size_t(s);
    if (ty_is_vla(t)) {
        Expr *base = sema_size_expr(s, t->base, loc);
        Expr *len;
        if (t->vla_len) {
            len = check_expr(s, t->vla_len);
            len = lvalue_conv(s, decay(s, len));
            len = make_implicit(s, len, st, IC_ASSIGN);
        } else {
            len = ast_expr(s->arena, EX_INT, loc);
            len->u.num.bits = 0;
            len->type = st;
            len->checked = true;
        }
        Expr *mul = ast_expr(s->arena, EX_BINARY, loc);
        mul->u.bin.op = BIN_MUL;
        mul->u.bin.lhs = len;
        mul->u.bin.rhs = base;
        mul->type = st;
        mul->checked = true;
        return mul;
    }
    Expr *e = ast_expr(s->arena, EX_INT, loc);
    e->u.num.bits = ty_size(t);
    e->type = st;
    e->checked = true;
    e->cv.kind = CV_INT;
    e->cv.v.i.bits = ty_size(t);
    e->cv.v.i.is_unsigned = true;
    return e;
}

/* ---- expressions ---- */

static void resolve_enum(Sema *s, Enum *en, Decl *first);

static Expr *check_ident(Sema *s, Expr *e)
{
    Decl *d = e->u.ident.decl;
    switch (d->kind) {
    case DK_ENUM_CONST:
        /* an enumeration declared in a block is not part of the declaration
           list sema walks, so its values are computed on first use */
        if (d->type && d->type->en && !d->type->en->resolved) {
            d->type->en->resolved = true;
            resolve_enum(s, d->type->en, d);
        }
        e->type = ty_basic(TY_INT);
        e->is_lvalue = false;
        e->cv.kind = CV_INT;
        e->cv.v.i.bits = (uint64_t)d->enum_value;
        e->cv.v.i.is_unsigned = false;
        return e;
    case DK_VAR:
        e->type = d->type;
        e->is_lvalue = true;
        return e;
    case DK_FUNC:
        e->type = d->type;
        e->is_lvalue = false;
        return e;
    case DK_PARAM:
        e->type = d->type;
        e->is_lvalue = true;
        return e;
    default:
        diag_report(s->diag, ERR_UNDECLARED, e->loc, d->name);
        e->type = ty_basic(TY_INT);
        e->is_lvalue = false;
        return e;
    }
}

static Expr *check_member(Sema *s, Expr *e)
{
    Expr *base = check_expr(s, e->u.member.base);
    Type *bt;
    bool lvalue;
    if (e->u.member.is_arrow) {
        base = decay(s, base);
        if (!ty_is_pointer(base->type)) {
            diag_report(s->diag, ERR_ARROW_NONPTR, e->loc, ty_str(base->type, s->arena));
            e->type = ty_basic(TY_INT);
            return e;
        }
        bt = base->type->base;
        lvalue = true;
    } else {
        bt = base->type;
        lvalue = base->is_lvalue;
    }
    if (!ty_is_record(bt)) {
        diag_report(s->diag, ERR_MEMBER_NONRECORD, e->loc, ty_str(bt, s->arena));
        e->type = ty_basic(TY_INT);
        return e;
    }
    layout_record(s, bt->rec);
    Field *f = ty_field_find(bt->rec, e->u.member.name);
    if (!f) {
        diag_report(s->diag, ERR_NO_MEMBER, e->loc, e->u.member.name,
                    ty_str(bt, s->arena));
        e->type = ty_basic(TY_INT);
        return e;
    }
    e->u.member.base = base;
    e->u.member.field = f;
    Type *ft = f->type;
    unsigned q = ty_quals(bt) & (Q_CONST | Q_VOLATILE);
    if (q && !ty_is_array(ft))
        ft = ty_qualified(s->arena, ft, ty_quals(ft) | q);
    e->type = ft;
    e->is_lvalue = lvalue;
    return e;
}

static Expr *check_subscript(Sema *s, Expr *e)
{
    Expr *base = check_expr(s, e->u.sub.base);
    Expr *index = check_expr(s, e->u.sub.index);
    Expr *add = ast_expr(s->arena, EX_BINARY, e->loc);
    add->u.bin.op = BIN_ADD;
    add->u.bin.lhs = base;
    add->u.bin.rhs = index;
    Expr *der = ast_expr(s->arena, EX_DEREF, e->loc);
    der->u.addr.operand = add;
    der = check_expr(s, der);
    *e = *der;
    return e;
}

static Expr *check_call(Sema *s, Expr *e)
{
    Expr *callee = check_expr(s, e->u.call.callee);
    callee = decay(s, callee);
    Type *ft = callee->type;
    if (!ty_is_pointer(ft) || !ty_is_func(ft->base)) {
        diag_report(s->diag, ERR_BAD_CALL, e->loc, ty_str(ft, s->arena));
        for (size_t i = 0; i < e->u.call.nargs; i++)
            e->u.call.args[i] = check_expr(s, e->u.call.args[i]);
        e->type = ty_basic(TY_INT);
        return e;
    }
    ft = ft->base;
    e->u.call.callee = callee;

    size_t nparams = 0;
    for (Param *p = ft->params; p; p = p->next)
        nparams++;
    bool proto = (ft->fn_flags & FN_PROTOTYPE) != 0;
    bool variadic = (ft->fn_flags & FN_VARIADIC) != 0;
    size_t nargs = e->u.call.nargs;
    if (proto && (nargs < nparams || (nargs > nparams && !variadic)))
        diag_report(s->diag, ERR_ARG_COUNT, e->loc, (int)nparams, (int)nargs);

    Param *p = ft->params;
    for (size_t i = 0; i < nargs; i++) {
        Expr *arg = check_expr(s, e->u.call.args[i]);
        arg = lvalue_conv(s, decay(s, arg));
        if (proto && p) {
            arg = assign_conv(s, arg, p->type, arg->loc);
            p = p->next;
        } else {
            arg = default_arg_promote(s, arg);
        }
        e->u.call.args[i] = arg;
    }
    e->type = ft->base;
    e->is_lvalue = false;
    return e;
}

static Expr *check_unary(Sema *s, Expr *e)
{
    Expr *op = check_expr(s, e->u.un.operand);
    op = lvalue_conv(s, decay(s, op));
    e->u.un.operand = op;
    switch (e->u.un.op) {
    case UN_PLUS:
    case UN_MINUS:
        if (!ty_is_arithmetic(op->type)) {
            diag_report(s->diag, ERR_BAD_OPERAND, e->loc, ast_unop_str(e->u.un.op),
                        ty_str(op->type, s->arena));
            e->type = ty_basic(TY_INT);
            return e;
        }
        op = int_promote(s, op);
        e->u.un.operand = op;
        e->type = op->type;
        return e;
    case UN_BITNOT:
        if (!ty_is_integer(op->type)) {
            diag_report(s->diag, ERR_BAD_OPERAND, e->loc, "~", ty_str(op->type, s->arena));
            e->type = ty_basic(TY_INT);
            return e;
        }
        op = int_promote(s, op);
        e->u.un.operand = op;
        e->type = op->type;
        return e;
    case UN_NOT:
        if (!ty_is_scalar(op->type)) {
            diag_report(s->diag, ERR_BAD_OPERAND, e->loc, "!", ty_str(op->type, s->arena));
            e->type = ty_basic(TY_INT);
            return e;
        }
        e->type = ty_basic(TY_INT);
        return e;
    }
    return e;
}

static Expr *check_addr(Sema *s, Expr *e)
{
    Expr *op = check_expr(s, e->u.addr.operand);
    if (ty_is_func(op->type)) {
        e->u.addr.operand = op;
        e->type = ty_pointer(s->arena, op->type);
        e->is_lvalue = false;
        return e;
    }
    if (!op->is_lvalue) {
        diag_report(s->diag, ERR_ADDR_NOT_LVALUE, e->loc);
        e->type = ty_pointer(s->arena, ty_basic(TY_INT));
        return e;
    }
    if (is_bitfield_expr(op))
        diag_report(s->diag, ERR_ADDR_NOT_LVALUE, e->loc);
    if (op->kind == EX_DEREF) {
        /* &*p is p */
        Expr *ptr = op->u.addr.operand;
        *e = *ptr;
        return e;
    }
    e->u.addr.operand = op;
    e->type = ty_pointer(s->arena, op->type);
    e->is_lvalue = false;
    return e;
}

static Expr *check_deref(Sema *s, Expr *e)
{
    Expr *op = check_expr(s, e->u.addr.operand);
    op = decay(s, op);
    e->u.addr.operand = op;
    if (!ty_is_pointer(op->type)) {
        diag_report(s->diag, ERR_DEREF_NONPTR, e->loc);
        e->type = ty_basic(TY_INT);
        e->is_lvalue = true;
        return e;
    }
    Type *pt = op->type->base;
    if (op->kind == EX_ADDR && !ty_is_func(pt)) {
        /* *&x is x */
        Expr *inner = op->u.addr.operand;
        *e = *inner;
        return e;
    }
    e->type = pt;
    e->is_lvalue = !ty_is_func(pt);
    return e;
}

static Expr *check_incdec(Sema *s, Expr *e)
{
    Expr *op = check_expr(s, e->u.postfix.operand);
    if (!op->is_lvalue) {
        diag_report(s->diag, ERR_NOT_LVALUE, e->loc);
    } else if (!is_modifiable_lvalue(s, op)) {
        diag_report(s->diag, ERR_NOT_MODIFIABLE, e->loc);
    }
    Type *t = ty_unqual(s->arena, op->type);
    if (!ty_is_arithmetic(t) && !ty_is_pointer(t))
        diag_report(s->diag, ERR_BAD_OPERAND, e->loc, e->u.postfix.is_inc ? "++" : "--",
                    ty_str(t, s->arena));
    if (ty_is_pointer(t) && !ty_is_complete(t->base))
        diag_report(s->diag, ERR_INCOMPLETE_OP, e->loc);
    e->u.postfix.operand = op;
    e->type = t;
    e->is_lvalue = false;
    return e;
}

/* Common type of a binary operation, used for compound assignment too. */
static Type *binary_common_type(Sema *s, BinOp op, Expr *l, Expr *r, SrcLoc loc,
                                bool *ok)
{
    *ok = true;
    switch (op) {
    case BIN_ADD:
    case BIN_SUB:
    case BIN_MUL:
    case BIN_DIV:
        if (ty_is_arithmetic(l->type) && ty_is_arithmetic(r->type))
            return usual_arith(l->type, r->type);
        if (op == BIN_ADD) {
            if (ty_is_pointer(l->type) && ty_is_integer(r->type))
                return l->type;
            if (ty_is_integer(l->type) && ty_is_pointer(r->type))
                return r->type;
        }
        if (op == BIN_SUB) {
            if (ty_is_pointer(l->type) && ty_is_integer(r->type))
                return l->type;
            if (ty_is_pointer(l->type) && ty_is_pointer(r->type)) {
                if (!ty_compatible(l->type->base, r->type->base))
                    diag_report(s->diag, ERR_PTR_MISMATCH, loc, ty_str(l->type, s->arena),
                                ty_str(r->type, s->arena));
                return ty_ptrdiff_t(s);
            }
        }
        break;
    case BIN_MOD:
    case BIN_AND:
    case BIN_XOR:
    case BIN_OR:
        if (ty_is_integer(l->type) && ty_is_integer(r->type))
            return usual_arith(l->type, r->type);
        break;
    case BIN_SHL:
    case BIN_SHR:
        if (ty_is_integer(l->type) && ty_is_integer(r->type))
            return promote_type(l->type);
        break;
    case BIN_LT:
    case BIN_GT:
    case BIN_LE:
    case BIN_GE:
    case BIN_EQ:
    case BIN_NE:
        if (ty_is_arithmetic(l->type) && ty_is_arithmetic(r->type))
            return usual_arith(l->type, r->type);
        if (ty_is_pointer(l->type) && ty_is_pointer(r->type))
            return l->type;
        if (ty_is_pointer(l->type) && is_null_pointer_constant(s, r))
            return l->type;
        if (ty_is_pointer(r->type) && is_null_pointer_constant(s, l))
            return r->type;
        if ((op == BIN_EQ || op == BIN_NE) && ty_is_pointer(l->type) &&
            ty_is_void(r->type))
            return l->type;
        break;
    case BIN_LAND:
    case BIN_LOR:
        if (ty_is_scalar(l->type) && ty_is_scalar(r->type))
            return ty_basic(TY_INT);
        break;
    }
    *ok = false;
    return ty_basic(TY_INT);
}

static Expr *check_binary(Sema *s, Expr *e)
{
    BinOp op = e->u.bin.op;
    Expr *l = check_expr(s, e->u.bin.lhs);
    Expr *r = check_expr(s, e->u.bin.rhs);
    l = lvalue_conv(s, decay(s, l));
    r = lvalue_conv(s, decay(s, r));

    if (op == BIN_LAND || op == BIN_LOR) {
        if (!ty_is_scalar(l->type) || !ty_is_scalar(r->type)) {
            diag_report(s->diag, ERR_BAD_OPERAND, e->loc, ast_binop_str(op),
                        ty_str(l->type, s->arena));
        }
        e->u.bin.lhs = l;
        e->u.bin.rhs = r;
        e->type = ty_basic(TY_INT);
        e->is_lvalue = false;
        return e;
    }

    bool is_cmp = op == BIN_LT || op == BIN_GT || op == BIN_LE || op == BIN_GE ||
                  op == BIN_EQ || op == BIN_NE;
    if (ty_is_integer(l->type))
        l = int_promote(s, l);
    if (ty_is_integer(r->type))
        r = int_promote(s, r);
    bool ok = false;
    Type *ct = binary_common_type(s, op, l, r, e->loc, &ok);
    if (!ok) {
        diag_report(s->diag, ERR_BAD_OPERAND, e->loc, ast_binop_str(op),
                    ty_str(l->type, s->arena));
        e->u.bin.lhs = l;
        e->u.bin.rhs = r;
        e->type = ty_basic(TY_INT);
        return e;
    }

    if (op == BIN_ADD || op == BIN_SUB) {
        if (ty_is_pointer(l->type) && ty_is_integer(r->type)) {
            if (!ty_is_complete(l->type->base))
                diag_report(s->diag, ERR_INCOMPLETE_OP, e->loc);
            e->u.bin.lhs = l;
            e->u.bin.rhs = r;
            e->type = l->type;
            e->is_lvalue = false;
            return e;
        }
        if (op == BIN_ADD && ty_is_integer(l->type) && ty_is_pointer(r->type)) {
            if (!ty_is_complete(r->type->base))
                diag_report(s->diag, ERR_INCOMPLETE_OP, e->loc);
            e->u.bin.lhs = l;
            e->u.bin.rhs = r;
            e->type = r->type;
            e->is_lvalue = false;
            return e;
        }
        if (op == BIN_SUB && ty_is_pointer(l->type) && ty_is_pointer(r->type)) {
            if (!ty_is_complete(l->type->base))
                diag_report(s->diag, ERR_INCOMPLETE_OP, e->loc);
            e->u.bin.lhs = l;
            e->u.bin.rhs = r;
            e->type = ty_ptrdiff_t(s);
            e->is_lvalue = false;
            return e;
        }
    }
    if (is_cmp) {
        if (ty_is_pointer(ct) && (ty_is_pointer(l->type) || ty_is_pointer(r->type))) {
            /* compare as pointers; convert the null constant side */
            if (ty_is_integer(l->type))
                l = make_implicit(s, l, ct, IC_PTR_CONV);
            else if (ty_is_integer(r->type))
                r = make_implicit(s, r, ct, IC_PTR_CONV);
            else if (!ty_compatible(l->type->base, r->type->base) &&
                     !ty_is_void(l->type->base) && !ty_is_void(r->type->base))
                diag_report(s->diag, ERR_PTR_MISMATCH, e->loc, ty_str(l->type, s->arena),
                            ty_str(r->type, s->arena));
        } else {
            l = convert_to(s, l, ct, IC_USUAL_ARITH);
            r = convert_to(s, r, ct, IC_USUAL_ARITH);
        }
        if (ty_is_arithmetic(l->type) && ty_is_signed(l->type) != ty_is_signed(r->type))
            diag_report(s->diag, WARN_SIGN_COMPARE, e->loc);
        e->u.bin.lhs = l;
        e->u.bin.rhs = r;
        e->type = ty_basic(TY_INT);
        e->is_lvalue = false;
        return e;
    }
    if (op == BIN_SHL || op == BIN_SHR) {
        l = int_promote(s, l);
        r = int_promote(s, r);
        e->u.bin.lhs = l;
        e->u.bin.rhs = r;
        e->type = l->type;
        e->is_lvalue = false;
        return e;
    }
    l = convert_to(s, l, ct, IC_USUAL_ARITH);
    r = convert_to(s, r, ct, IC_USUAL_ARITH);
    e->u.bin.lhs = l;
    e->u.bin.rhs = r;
    e->type = ct;
    e->is_lvalue = false;
    return e;
}

static BinOp assign_to_binop(AssignOp op)
{
    switch (op) {
    case ASG_ADD:
        return BIN_ADD;
    case ASG_SUB:
        return BIN_SUB;
    case ASG_MUL:
        return BIN_MUL;
    case ASG_DIV:
        return BIN_DIV;
    case ASG_MOD:
        return BIN_MOD;
    case ASG_SHL:
        return BIN_SHL;
    case ASG_SHR:
        return BIN_SHR;
    case ASG_AND:
        return BIN_AND;
    case ASG_XOR:
        return BIN_XOR;
    case ASG_OR:
        return BIN_OR;
    default:
        return BIN_ADD;
    }
}

static Expr *check_assign(Sema *s, Expr *e)
{
    Expr *lhs = check_expr(s, e->u.assign.lhs);
    if (!lhs->is_lvalue)
        diag_report(s->diag, ERR_NOT_LVALUE, e->loc);
    else if (!is_modifiable_lvalue(s, lhs))
        diag_report(s->diag, ERR_NOT_MODIFIABLE, e->loc);

    Expr *rhs = check_expr(s, e->u.assign.rhs);
    rhs = lvalue_conv(s, decay(s, rhs));
    Type *lt = ty_unqual(s->arena, lhs->type);

    if (e->u.assign.op == ASG_ASSIGN) {
        rhs = assign_conv(s, rhs, lt, e->loc);
    } else {
        BinOp op = assign_to_binop(e->u.assign.op);
        if (ty_is_pointer(lt) && ty_is_integer(rhs->type) &&
            (op == BIN_ADD || op == BIN_SUB)) {
            if (!ty_is_complete(lt->base))
                diag_report(s->diag, ERR_INCOMPLETE_OP, e->loc);
            /* pointer += integer: the IR builder scales */
        } else {
            bool ok = false;
            Type *ct = binary_common_type(s, op, lhs, rhs, e->loc, &ok);
            if (!ok) {
                diag_report(s->diag, ERR_BAD_OPERAND, e->loc, ast_assignop_str(e->u.assign.op),
                            ty_str(lhs->type, s->arena));
            } else if (op == BIN_SHL || op == BIN_SHR) {
                rhs = int_promote(s, rhs);
            } else {
                rhs = convert_to(s, rhs, ct, IC_USUAL_ARITH);
            }
        }
    }
    e->u.assign.lhs = lhs;
    e->u.assign.rhs = rhs;
    e->type = lt;
    e->is_lvalue = false;
    return e;
}

static Expr *check_cond(Sema *s, Expr *e)
{
    Expr *c = check_expr(s, e->u.cond.cond);
    c = scalar_operand(s, c);
    Expr *t = check_expr(s, e->u.cond.then_);
    Expr *f = check_expr(s, e->u.cond.else_);
    t = lvalue_conv(s, decay(s, t));
    f = lvalue_conv(s, decay(s, f));

    Type *rt;
    if (ty_is_arithmetic(t->type) && ty_is_arithmetic(f->type)) {
        rt = usual_arith(t->type, f->type);
        t = convert_to(s, t, rt, IC_USUAL_ARITH);
        f = convert_to(s, f, rt, IC_USUAL_ARITH);
    } else if (ty_is_void(t->type) || ty_is_void(f->type)) {
        rt = ty_basic(TY_VOID);
    } else if (ty_is_record(t->type) && ty_compatible(t->type, f->type)) {
        rt = t->type;
    } else if (ty_is_pointer(t->type) && ty_is_pointer(f->type)) {
        Type *tb = t->type->base;
        Type *fb = f->type->base;
        if (ty_is_void(tb) || ty_is_void(fb))
            rt = ty_pointer(s->arena, ty_qualified(s->arena, ty_basic(TY_VOID),
                                                   ty_quals(tb) | ty_quals(fb)));
        else if (ty_compatible(ty_unqual(s->arena, tb), ty_unqual(s->arena, fb)))
            /* differently qualified versions of compatible types combine */
            rt = ty_pointer(s->arena, ty_qualified(s->arena, tb, ty_quals(tb) | ty_quals(fb)));
        else {
            diag_report(s->diag, ERR_PTR_MISMATCH, e->loc, ty_str(t->type, s->arena),
                        ty_str(f->type, s->arena));
            rt = t->type;
        }
        t = convert_to(s, t, rt, IC_PTR_CONV);
        f = convert_to(s, f, rt, IC_PTR_CONV);
    } else if (ty_is_pointer(t->type) && is_null_pointer_constant(s, f)) {
        rt = t->type;
        f = make_implicit(s, f, rt, IC_PTR_CONV);
    } else if (ty_is_pointer(f->type) && is_null_pointer_constant(s, t)) {
        rt = f->type;
        t = make_implicit(s, t, rt, IC_PTR_CONV);
    } else {
        diag_report(s->diag, ERR_TYPE_MISMATCH, e->loc, ty_str(t->type, s->arena),
                    ty_str(f->type, s->arena));
        rt = t->type;
    }
    e->u.cond.cond = c;
    e->u.cond.then_ = t;
    e->u.cond.else_ = f;
    e->type = rt;
    e->is_lvalue = false;
    return e;
}

static Expr *check_cast(Sema *s, Expr *e)
{
    Type *to = e->u.cast.ty;
    sema_resolve_type(s, to);
    Expr *op = check_expr(s, e->u.cast.operand);
    op = lvalue_conv(s, decay(s, op));
    e->u.cast.operand = op;
    if (ty_is_void(to)) {
        e->type = to;
        return e;
    }
    if (ty_is_scalar(to)) {
        if (!ty_is_scalar(op->type))
            diag_report(s->diag, ERR_BAD_OPERAND, e->loc, "a cast",
                        ty_str(op->type, s->arena));
        e->type = to;
        return e;
    }
    if (ty_is_record(to)) {
        if (!ty_compatible(to, op->type))
            diag_report(s->diag, ERR_BAD_OPERAND, e->loc, "a cast",
                        ty_str(op->type, s->arena));
        e->type = to;
        return e;
    }
    diag_report(s->diag, ERR_BAD_OPERAND, e->loc, "a cast", ty_str(to, s->arena));
    e->type = to;
    return e;
}

static Expr *check_sizeof(Sema *s, Expr *e)
{
    Type *t;
    if (e->u.szof.ty) {
        t = e->u.szof.ty;
        sema_resolve_type(s, t);
    } else {
        Expr *op = check_expr(s, e->u.szof.operand);
        e->u.szof.operand = op;
        t = op->type;
        if (is_bitfield_expr(op))
            diag_report(s->diag, ERR_SIZEOF_BITFIELD, e->loc);
    }
    if (ty_is_func(t))
        diag_report(s->diag, ERR_SIZEOF_FUNC, e->loc);
    else if (ty_is_void(t))
        diag_report(s->diag, ERR_SIZEOF_VOID, e->loc);
    else if (!ty_is_vla(t) && !ty_is_complete(t))
        diag_report(s->diag, ERR_SIZEOF_INCOMPLETE, e->loc);
    e->u.szof.ty = t;
    e->type = ty_size_t(s);
    e->is_lvalue = false;
    if (!ty_is_vla(t)) {
        e->cv.kind = CV_INT;
        e->cv.v.i.bits = ty_size(t);
        e->cv.v.i.is_unsigned = true;
    }
    return e;
}

static Expr *check_compound_lit(Sema *s, Expr *e)
{
    Type *t = e->u.clit.ty;
    sema_resolve_type(s, t);
    if (ty_is_vla(t)) {
        diag_report(s->diag, ERR_VLA_INIT, e->loc);
        e->type = t;
        e->is_lvalue = true;
        return e;
    }
    bool unknown_size = t->kind == TY_ARRAY && t->len == 0 && !t->array_len_expr;
    if (!ty_is_complete(t) && !unknown_size) {
        diag_report(s->diag, ERR_INCOMPLETE, e->loc, ty_str(t, s->arena));
        e->type = t;
        e->is_lvalue = true;
        return e;
    }
    bool is_static = !s->cur_func;
    char *name = arena_printf(s->arena, "__compound.%d", s->str_counter++);
    Decl *d = ast_decl(s->arena, DK_VAR, intern_cstr(s->intern, name), t, e->loc);
    d->is_definition = true;
    d->is_builtin = true;
    d->is_global = is_static;
    d->sc = is_static ? SC_STATIC : SC_NONE;
    d->init = e->u.clit.init;

    InitPlan *plan = (InitPlan *)arena_alloc(s->arena, sizeof(InitPlan), 8);
    sema_plan_init(s, plan);
    sema_flatten_init(s, t, e->u.clit.init, is_static, plan);
    if (t->kind == TY_ARRAY && t->len == 0 && plan->inferred_len)
        t->len = plan->inferred_len;
    d->cg = plan;
    if (is_static)
        scope_declare(s->tu->file_scope, d);
    e->u.clit.decl = d;
    e->type = t;
    e->is_lvalue = true;
    return e;
}

static Expr *check_builtin(Sema *s, Expr *e)
{
    switch (e->u.builtin.kind) {
    case BUILTIN_VA_START:
    case BUILTIN_VA_END:
        e->u.builtin.ap = check_expr(s, e->u.builtin.ap);
        if (e->u.builtin.src)
            e->u.builtin.src = check_expr(s, e->u.builtin.src);
        e->type = ty_basic(TY_VOID);
        return e;
    case BUILTIN_VA_COPY:
        e->u.builtin.ap = check_expr(s, e->u.builtin.ap);
        e->u.builtin.src = check_expr(s, e->u.builtin.src);
        e->type = ty_basic(TY_VOID);
        return e;
    case BUILTIN_VA_ARG: {
        e->u.builtin.ap = check_expr(s, e->u.builtin.ap);
        Type *t = e->u.builtin.arg_type;
        sema_resolve_type(s, t);
        if (!ty_is_complete(t))
            diag_report(s->diag, ERR_INCOMPLETE, e->loc, ty_str(t, s->arena));
        e->type = t;
        e->is_lvalue = false;
        return e;
    }
    case BUILTIN_INFF:
    case BUILTIN_NANF: {
        e->type = ty_basic(TY_FLOAT);
        float f;
        uint32_t bits = e->u.builtin.kind == BUILTIN_INFF ? 0x7f800000u : 0x7fc00000u;
        memcpy(&f, &bits, sizeof f);
        double d = (double)f;
        uint64_t dbits;
        memcpy(&dbits, &d, sizeof dbits);
        e->cv.kind = CV_FLOAT;
        e->cv.v.f = d;
        e->u.num.bits = dbits;
        return e;
    }
    case BUILTIN_HUGE_VAL: {
        e->type = ty_basic(TY_DOUBLE);
        double d;
        uint64_t bits = 0x7ff0000000000000ull;
        memcpy(&d, &bits, sizeof d);
        e->cv.kind = CV_FLOAT;
        e->cv.v.f = d;
        e->u.num.bits = bits;
        return e;
    }
    }
    e->type = ty_basic(TY_INT);
    return e;
}

static Expr *check_expr(Sema *s, Expr *e)
{
    if (!e)
        return NULL;
    if (e->checked)
        return e;
    e->checked = true;

    switch (e->kind) {
    case EX_POISON:
        if (!e->type)
            e->type = ty_basic(TY_INT);
        return e;
    case EX_INT:
        e->cv.kind = CV_INT;
        e->cv.v.i.bits = e->u.num.bits;
        e->cv.v.i.is_unsigned = !ty_is_signed(e->type);
        return e;
    case EX_CHAR:
        e->cv.kind = CV_INT;
        e->cv.v.i.bits = (uint64_t)e->u.chr.value;
        e->cv.v.i.is_unsigned = false;
        return e;
    case EX_FLOAT: {
        e->cv.kind = CV_FLOAT;
        if (e->type->kind == TY_FLOAT) {
            float f;
            memcpy(&f, &e->u.num.bits, sizeof f);
            e->cv.v.f = (double)f;
        } else {
            memcpy(&e->cv.v.f, &e->u.num.bits, sizeof e->cv.v.f);
        }
        return e;
    }
    case EX_STRING:
        if (!e->u.str.label)
            e->u.str.label = arena_printf(s->arena, "__str.%d", s->str_counter++);
        return e;
    case EX_IDENT:
        return check_ident(s, e);
    case EX_PAREN: {
        Expr *inner = check_expr(s, e->u.paren.inner);
        e->u.paren.inner = inner;
        e->type = inner->type;
        e->is_lvalue = inner->is_lvalue;
        return e;
    }
    case EX_MEMBER:
        return check_member(s, e);
    case EX_SUBSCRIPT:
        return check_subscript(s, e);
    case EX_CALL:
        return check_call(s, e);
    case EX_UNARY:
        return check_unary(s, e);
    case EX_ADDR:
        return check_addr(s, e);
    case EX_DEREF:
        return check_deref(s, e);
    case EX_POSTFIX:
        return check_incdec(s, e);
    case EX_BINARY:
        return check_binary(s, e);
    case EX_ASSIGN:
        return check_assign(s, e);
    case EX_COND:
        return check_cond(s, e);
    case EX_CAST:
        return check_cast(s, e);
    case EX_IMPLICIT:
        e->u.imp.operand = check_expr(s, e->u.imp.operand);
        return e;
    case EX_SIZEOF:
        return check_sizeof(s, e);
    case EX_COMPOUND_LIT:
        return check_compound_lit(s, e);
    case EX_COMMA: {
        Expr *l = check_expr(s, e->u.comma.lhs);
        Expr *r = check_expr(s, e->u.comma.rhs);
        e->u.comma.lhs = l;
        e->u.comma.rhs = r;
        e->type = r->type;
        e->is_lvalue = false;
        return e;
    }
    case EX_BUILTIN:
        return check_builtin(s, e);
    }
    e->type = ty_basic(TY_INT);
    return e;
}

/* ---- statements ---- */

static bool stmt_always_returns(const Stmt *st);

static bool has_break(const Stmt *st)
{
    if (!st)
        return false;
    switch (st->kind) {
    case ST_BREAK:
        return true;
    case ST_COMPOUND:
        for (size_t i = 0; i < st->u.compound.n; i++)
            if (has_break(st->u.compound.items[i]))
                return true;
        return false;
    case ST_IF:
        return has_break(st->u.if_.then_) || has_break(st->u.if_.else_);
    case ST_LABEL:
        return has_break(st->u.label.stmt);
    case ST_CASE:
        return has_break(st->u.case_.stmt);
    case ST_DEFAULT:
        return has_break(st->u.default_.stmt);
    default:
        return false; /* nested loops and switches have their own breaks */
    }
}

static bool stmt_always_returns(const Stmt *st)
{
    if (!st)
        return false;
    switch (st->kind) {
    case ST_RETURN:
    case ST_GOTO:
        return true;
    case ST_COMPOUND:
        for (size_t i = 0; i < st->u.compound.n; i++)
            if (stmt_always_returns(st->u.compound.items[i]))
                return true;
        return false;
    case ST_IF:
        return st->u.if_.else_ && stmt_always_returns(st->u.if_.then_) &&
               stmt_always_returns(st->u.if_.else_);
    case ST_WHILE: {
        Expr *c = st->u.loop.cond;
        if (c && c->cv.kind == CV_INT && c->cv.v.i.bits != 0)
            return !has_break(st->u.loop.body);
        return false;
    }
    case ST_FOR:
        if (!st->u.for_.cond)
            return !has_break(st->u.for_.body);
        return false;
    case ST_SWITCH: {
        if (!has_break(st->u.switch_.body))
            return stmt_always_returns(st->u.switch_.body);
        return false;
    }
    case ST_LABEL:
        return stmt_always_returns(st->u.label.stmt);
    case ST_CASE:
        return stmt_always_returns(st->u.case_.stmt);
    case ST_DEFAULT:
        return stmt_always_returns(st->u.default_.stmt);
    default:
        return false;
    }
}

static void check_switch_cond(Sema *s, Stmt *st)
{
    Expr *c = check_expr(s, st->u.switch_.cond);
    c = lvalue_conv(s, decay(s, c));
    c = int_promote(s, c);
    if (!ty_is_integer(c->type)) {
        diag_report(s->diag, ERR_BAD_OPERAND, st->loc, "switch",
                    ty_str(c->type, s->arena));
        c = make_implicit(s, c, ty_basic(TY_INT), IC_ASSIGN);
    }
    st->u.switch_.cond = c;
}

static void check_stmt(Sema *s, Stmt *st)
{
    if (!st)
        return;
    switch (st->kind) {
    case ST_COMPOUND:
        for (size_t i = 0; i < st->u.compound.n; i++)
            check_stmt(s, st->u.compound.items[i]);
        break;
    case ST_EXPR:
        st->u.expr.e = check_expr(s, st->u.expr.e);
        break;
    case ST_IF:
        st->u.if_.cond = scalar_operand(s, check_expr(s, st->u.if_.cond));
        check_stmt(s, st->u.if_.then_);
        check_stmt(s, st->u.if_.else_);
        break;
    case ST_WHILE:
    case ST_DO:
        st->u.loop.cond = scalar_operand(s, check_expr(s, st->u.loop.cond));
        s->loop_depth++;
        check_stmt(s, st->u.loop.body);
        s->loop_depth--;
        break;
    case ST_FOR: {
        unsigned saved_vla = s->vla_depth;
        check_stmt(s, st->u.for_.init);
        if (st->u.for_.cond)
            st->u.for_.cond = scalar_operand(s, check_expr(s, st->u.for_.cond));
        if (st->u.for_.step)
            st->u.for_.step = check_expr(s, st->u.for_.step);
        s->loop_depth++;
        check_stmt(s, st->u.for_.body);
        s->loop_depth--;
        s->vla_depth = saved_vla;
        break;
    }
    case ST_SWITCH: {
        check_switch_cond(s, st);
        Type *saved_type = s->switch_type;
        Vec saved_cases = s->case_values;
        s->switch_type = st->u.switch_.cond->type;
        vec_init(&s->case_values, s->arena, sizeof(int64_t));
        s->switch_depth++;
        check_stmt(s, st->u.switch_.body);
        s->switch_depth--;
        s->switch_type = saved_type;
        s->case_values = saved_cases;
        break;
    }
    case ST_CASE: {
        Expr *v = check_expr(s, st->u.case_.value_expr);
        int64_t val = 0;
        if (!s->switch_type) {
            /* already diagnosed by the parser */
        } else if (!const_eval_int(s, v, &val)) {
            diag_report(s->diag, ERR_CASE_NOT_CONST, st->loc);
        } else {
            /* The value is converted to the promoted type of the control
               expression. */
            unsigned bits = (unsigned)(ty_size(s->switch_type) * 8);
            if (bits < 64) {
                uint64_t mask = ((uint64_t)1 << bits) - 1;
                uint64_t u = (uint64_t)val & mask;
                if (ty_is_signed(s->switch_type) && (u & ((uint64_t)1 << (bits - 1))))
                    u |= ~mask;
                val = (int64_t)u;
            }
            for (size_t i = 0; i < vec_len(&s->case_values); i++)
                if (vec_get(&s->case_values, int64_t, i) == val)
                    diag_report(s->diag, ERR_DUP_CASE, st->loc,
                                arena_printf(s->arena, "%lld", (long long)val));
            vec_push_val(&s->case_values, int64_t, val);
        }
        st->u.case_.value = val;
        check_stmt(s, st->u.case_.stmt);
        break;
    }
    case ST_DEFAULT:
        check_stmt(s, st->u.default_.stmt);
        break;
    case ST_LABEL: {
        LabelInfo *li = (LabelInfo *)vec_push(&s->labels);
        li->name = st->u.label.name;
        li->vla_depth = s->vla_depth;
        li->loc = st->loc;
        check_stmt(s, st->u.label.stmt);
        break;
    }
    case ST_GOTO: {
        LabelInfo *gi = (LabelInfo *)vec_push(&s->gotos);
        gi->name = st->u.goto_.name;
        gi->vla_depth = s->vla_depth;
        gi->loc = st->loc;
        break;
    }
    case ST_BREAK:
    case ST_CONTINUE:
    case ST_NULL:
        break;
    case ST_RETURN: {
        Expr *v = st->u.ret.value;
        Type *rt = s->cur_func ? s->cur_func->type->base : ty_basic(TY_INT);
        if (v) {
            v = check_expr(s, v);
            if (ty_is_void(rt)) {
                diag_report(s->diag, ERR_RETURN_VOID, st->loc, s->cur_func->name);
            } else {
                v = lvalue_conv(s, decay(s, v));
                v = assign_conv(s, v, rt, st->loc);
            }
        } else if (!ty_is_void(rt) && s->cur_func) {
            diag_report(s->diag, ERR_RETURN_NO_VALUE, st->loc, s->cur_func->name);
        }
        st->u.ret.value = v;
        break;
    }
    case ST_DECL:
        for (size_t i = 0; i < st->u.decl.n; i++)
            check_decl(s, st->u.decl.decls[i], false);
        break;
    case ST_POISON:
        break;
    }
}

/* ---- declarations ---- */

/* Computes the values of the constants of an enumeration. */
static void resolve_enum(Sema *s, Enum *en, Decl *first)
{
    int64_t next = 0;
    for (EnumConst *ec = en->consts; ec; ec = ec->next) {
        Decl *d = ec->decl;
        if (!d)
            continue;
        if (d->init) {
            Expr *e = check_expr(s, d->init->u.expr);
            int64_t v = 0;
            if (!const_eval_int(s, e, &v)) {
                diag_report(s->diag, ERR_ENUM_NONCONST, d->loc);
                v = next;
            }
            next = v;
        }
        d->enum_value = next;
        ec->value = next;
        next++;
        (void)first;
    }
}

static void check_var_init(Sema *s, Decl *d, bool file_scope)
{
    if (!d->init)
        return;
    Type *t = d->type;
    if (ty_is_vla(t)) {
        diag_report(s->diag, ERR_VLA_INIT, d->loc);
        return;
    }
    if (ty_is_func(t)) {
        diag_report(s->diag, ERR_INIT_TYPE, d->loc, ty_str(t, s->arena), "an initializer");
        return;
    }
    bool is_static = file_scope || d->sc == SC_STATIC || d->sc == SC_EXTERN;
    InitPlan *plan = (InitPlan *)arena_alloc(s->arena, sizeof(InitPlan), 8);
    sema_plan_init(s, plan);
    sema_flatten_init(s, t, d->init, is_static, plan);
    if (t->kind == TY_ARRAY && t->len == 0 && plan->inferred_len)
        t->len = plan->inferred_len;
    if (!ty_is_complete(t))
        diag_report(s->diag, ERR_INCOMPLETE, d->loc, ty_str(t, s->arena));
    d->cg = plan;
}

static void check_func_body(Sema *s, Decl *d)
{
    s->cur_func = d;
    s->loop_depth = 0;
    s->switch_depth = 0;
    s->switch_type = NULL;
    s->vla_depth = 0;
    vec_clear(&s->labels);
    vec_clear(&s->gotos);
    vec_clear(&s->locals);

    for (size_t i = 0; i < vec_len(&d->params); i++) {
        Decl *p = vec_get(&d->params, Decl *, i);
        sema_resolve_type(s, p->type);
        if (!ty_is_complete(p->type))
            diag_report(s->diag, ERR_INCOMPLETE, p->loc, ty_str(p->type, s->arena));
    }
    check_stmt(s, d->body);

    for (size_t i = 0; i < vec_len(&s->gotos); i++) {
        LabelInfo *g = &vec_get(&s->gotos, LabelInfo, i);
        for (size_t k = 0; k < vec_len(&s->labels); k++) {
            LabelInfo *l = &vec_get(&s->labels, LabelInfo, k);
            if (l->name == g->name && l->vla_depth > g->vla_depth) {
                diag_report(s->diag, ERR_VLA_GOTO, g->loc);
                break;
            }
        }
    }
    Type *rt = d->type->base;
    bool is_main = strcmp(d->name, "main") == 0;
    if (!ty_is_void(rt) && !is_main && !stmt_always_returns(d->body))
        diag_report(s->diag, WARN_RETURN_TYPE, d->loc);
    for (size_t i = 0; i < vec_len(&s->locals); i++) {
        Decl *l = vec_get(&s->locals, Decl *, i);
        if (!l->is_used && !l->is_param)
            diag_report(s->diag, WARN_UNUSED_VAR, l->loc, l->name);
    }
    s->cur_func = NULL;
}

static void check_decl(Sema *s, Decl *d, bool file_scope)
{
    if (d->is_builtin && d->kind == DK_TYPEDEF)
        return;
    d->is_global = file_scope || d->sc == SC_EXTERN;
    sema_resolve_type(s, d->type);

    switch (d->kind) {
    case DK_TYPEDEF:
    case DK_BUILTIN_TYPE:
        return;
    case DK_ENUM_CONST:
        if (d->type->en && !d->type->en->resolved) {
            d->type->en->resolved = true;
            resolve_enum(s, d->type->en, d);
        }
        return;
    case DK_PARAM:
        return;
    case DK_FUNC:
        if (file_scope)
            d->linkage = d->sc == SC_STATIC ? LK_INTERNAL : LK_EXTERNAL;
        else
            d->linkage = LK_EXTERNAL;
        if (d->has_body && d->body)
            check_func_body(s, d);
        return;
    case DK_VAR: {
        if (file_scope) {
            d->linkage = d->sc == SC_STATIC ? LK_INTERNAL : LK_EXTERNAL;
        } else {
            d->linkage = d->sc == SC_EXTERN ? LK_EXTERNAL : LK_NONE;
        }
        if (ty_is_variably_modified(d->type)) {
            if (file_scope || d->sc == SC_STATIC)
                diag_report(s->diag, ERR_VLA_STATIC, d->loc);
            else if (d->sc == SC_EXTERN)
                diag_report(s->diag, ERR_VLA_LINKAGE, d->loc);
            if (s->cur_func)
                s->vla_depth++;
        }
        if (ty_is_func(d->type)) {
            diag_report(s->diag, ERR_BAD_DECLARATOR, d->loc);
            return;
        }
        if (!d->init && !ty_is_complete(d->type) && d->type->kind != TY_ARRAY)
            diag_report(s->diag, ERR_INCOMPLETE, d->loc, ty_str(d->type, s->arena));
        if (d->init)
            check_var_init(s, d, file_scope);
        else if (!ty_is_complete(d->type) && d->type->kind == TY_ARRAY && file_scope &&
                 d->sc != SC_EXTERN)
            diag_report(s->diag, ERR_INCOMPLETE, d->loc, ty_str(d->type, s->arena));
        if (!file_scope && s->cur_func && d->sc != SC_EXTERN)
            vec_push_val(&s->locals, Decl *, d);
        return;
    }
    default:
        return;
    }
}

Expr *sema_check_expr(Sema *s, Expr *e)
{
    return check_expr(s, e);
}

Expr *sema_decay(Sema *s, Expr *e)
{
    return decay(s, e);
}

Expr *sema_lvalue_conv(Sema *s, Expr *e)
{
    return lvalue_conv(s, e);
}

Expr *sema_assign_conv(Sema *s, Expr *rhs, Type *lt, SrcLoc loc)
{
    return assign_conv(s, rhs, lt, loc);
}

/* ---- driver ---- */

Sema *sema_create(CompilerContext *ctx, TranslationUnit *tu)
{
    Sema *s = (Sema *)arena_alloc(ctx->arena, sizeof(Sema), 8);
    s->ctx = ctx;
    s->arena = ctx->arena;
    s->intern = &ctx->intern;
    s->diag = &ctx->diag;
    s->tu = tu;
    s->cur_func = NULL;
    s->switch_type = NULL;
    vec_init(&s->case_values, ctx->arena, sizeof(int64_t));
    s->loop_depth = 0;
    s->switch_depth = 0;
    s->vla_depth = 0;
    vec_init(&s->labels, ctx->arena, sizeof(LabelInfo));
    vec_init(&s->gotos, ctx->arena, sizeof(LabelInfo));
    vec_init(&s->locals, ctx->arena, sizeof(Decl *));
    vec_init(&s->records, ctx->arena, sizeof(Record *));
    s->str_counter = 0;
    return s;
}

bool sema_check(Sema *s)
{
    Scope *fs = s->tu->file_scope;
    size_t i = 0;
    /* The declaration list can grow while checking (synthetic objects for
       file-scope compound literals), so index it rather than iterate. */
    while (i < vec_len(&fs->decls)) {
        Decl *d = vec_get(&fs->decls, Decl *, i);
        i++;
        if (s->diag->fatal)
            break;
        check_decl(s, d, true);
    }
    /* Warnings about unused file-scope objects with internal linkage. */
    for (size_t k = 0; k < vec_len(&fs->decls); k++) {
        Decl *d = vec_get(&fs->decls, Decl *, k);
        if (d->is_builtin || d->is_used)
            continue;
        if (d->kind == DK_FUNC && d->linkage == LK_INTERNAL)
            diag_report(s->diag, WARN_UNUSED_FUNC, d->loc, d->name);
        else if (d->kind == DK_VAR && d->linkage == LK_INTERNAL && d->sc == SC_STATIC)
            diag_report(s->diag, WARN_UNUSED_VAR, d->loc, d->name);
    }
    return !diag_has_errors(s->diag);
}
