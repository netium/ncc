/* Constant expression evaluation.
 *
 * Integer constant expressions, arithmetic constant expressions and address
 * constants are all folded here. Signed overflow is diagnosed; unsigned
 * arithmetic wraps as the language requires. */

#include "sema/sema.h"

#include <stdint.h>
#include <string.h>

static bool cv_convert(Sema *s, ConstVal *v, Type *to, ConstVal *out);

static uint64_t truncate_int(uint64_t v, Type *t)
{
    unsigned bits = (unsigned)(ty_size(t) * 8);
    if (bits == 0 || bits >= 64)
        return v;
    uint64_t mask = ((uint64_t)1 << bits) - 1;
    v &= mask;
    if (ty_is_signed(t) && (v & ((uint64_t)1 << (bits - 1))))
        v |= ~mask;
    return v;
}

static bool fits_signed(int64_t v, Type *t)
{
    unsigned bits = (unsigned)(ty_size(t) * 8);
    if (bits == 0 || bits >= 64)
        return true;
    int64_t min = -((int64_t)1 << (bits - 1));
    int64_t max = ((int64_t)1 << (bits - 1)) - 1;
    return v >= min && v <= max;
}

static double cv_to_double(const ConstVal *v)
{
    if (v->kind == CV_FLOAT)
        return v->v.f;
    return v->v.i.is_unsigned ? (double)v->v.i.bits : (double)(int64_t)v->v.i.bits;
}

static bool cv_is_true(const ConstVal *v)
{
    if (v->kind == CV_FLOAT)
        return v->v.f != 0.0;
    if (v->kind == CV_ADDR)
        return v->v.addr.sym != NULL || v->v.addr.off != 0;
    return v->v.i.bits != 0;
}

static bool eval_lvalue_addr(Sema *s, Expr *e, ConstVal *out)
{
    if (!e)
        return false;
    switch (e->kind) {
    case EX_PAREN:
        return eval_lvalue_addr(s, e->u.paren.inner, out);
    case EX_IDENT: {
        Decl *d = e->u.ident.decl;
        if (d->kind == DK_FUNC || (d->kind == DK_VAR && d->is_global)) {
            out->kind = CV_ADDR;
            out->v.addr.sym = d->name;
            out->v.addr.off = 0;
            return true;
        }
        return false;
    }
    case EX_STRING:
        out->kind = CV_ADDR;
        out->v.addr.sym = e->u.str.label;
        out->v.addr.off = 0;
        return true;
    case EX_DEREF:
        /* &*p is p */
        return const_eval(s, e->u.addr.operand, out, true);
    case EX_MEMBER: {
        Field *f = e->u.member.field;
        if (!f || f->is_bitfield)
            return false;
        ConstVal base;
        if (e->u.member.is_arrow) {
            if (!const_eval(s, e->u.member.base, &base, true))
                return false;
        } else if (!eval_lvalue_addr(s, e->u.member.base, &base)) {
            return false;
        }
        if (base.kind != CV_ADDR)
            return false;
        *out = base;
        out->v.addr.off += (int64_t)f->offset;
        return true;
    }
    case EX_COMPOUND_LIT: {
        Decl *d = e->u.clit.decl;
        if (d && d->is_global) {
            out->kind = CV_ADDR;
            out->v.addr.sym = d->name;
            out->v.addr.off = 0;
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

static bool cv_convert(Sema *s, ConstVal *v, Type *to, ConstVal *out)
{
    (void)s;
    if (ty_is_integer(to)) {
        if (v->kind == CV_INT) {
            out->kind = CV_INT;
            out->v.i.bits = truncate_int(v->v.i.bits, to);
            out->v.i.is_unsigned = !ty_is_signed(to);
            return true;
        }
        if (v->kind == CV_FLOAT) {
            double d = v->v.f;
            uint64_t u;
            if (ty_is_signed(to)) {
                int64_t i;
                if (d >= 9223372036854775807.0)
                    i = INT64_MAX;
                else if (d <= -9223372036854775808.0)
                    i = INT64_MIN;
                else
                    i = (int64_t)d;
                u = (uint64_t)i;
            } else {
                if (d >= 18446744073709551615.0)
                    u = UINT64_MAX;
                else if (d <= 0.0)
                    u = 0;
                else
                    u = (uint64_t)d;
            }
            out->kind = CV_INT;
            out->v.i.bits = truncate_int(u, to);
            out->v.i.is_unsigned = !ty_is_signed(to);
            return true;
        }
        if (v->kind == CV_ADDR) {
            if (v->v.addr.sym == NULL) {
                out->kind = CV_INT;
                out->v.i.bits = truncate_int((uint64_t)v->v.addr.off, to);
                out->v.i.is_unsigned = !ty_is_signed(to);
                return true;
            }
            *out = *v; /* an address in an integer slot */
            return true;
        }
        return false;
    }
    if (ty_is_floating(to)) {
        double d;
        if (v->kind == CV_INT || v->kind == CV_FLOAT)
            d = cv_to_double(v);
        else
            return false;
        if (to->kind == TY_FLOAT)
            d = (double)(float)d;
        out->kind = CV_FLOAT;
        out->v.f = d;
        return true;
    }
    if (ty_is_pointer(to)) {
        if (v->kind == CV_INT) {
            out->kind = CV_ADDR;
            out->v.addr.sym = NULL;
            out->v.addr.off = (int64_t)v->v.i.bits;
            return true;
        }
        if (v->kind == CV_ADDR) {
            *out = *v;
            return true;
        }
        return false;
    }
    if (ty_is_void(to)) {
        *out = *v;
        return true;
    }
    return false;
}

static bool fold_unary(Sema *s, Expr *e, ConstVal *out, bool allow_addr)
{
    ConstVal v;
    if (!const_eval(s, e->u.un.operand, &v, allow_addr))
        return false;
    switch (e->u.un.op) {
    case UN_PLUS:
        *out = v;
        return true;
    case UN_MINUS:
        if (v.kind == CV_FLOAT) {
            out->kind = CV_FLOAT;
            out->v.f = -v.v.f;
            return true;
        }
        if (v.kind != CV_INT)
            return false;
        if (!v.v.i.is_unsigned && !fits_signed(-(int64_t)v.v.i.bits, e->type)) {
            diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
            return false;
        }
        out->kind = CV_INT;
        out->v.i.bits = truncate_int((uint64_t)(-(int64_t)v.v.i.bits), e->type);
        out->v.i.is_unsigned = v.v.i.is_unsigned;
        return true;
    case UN_BITNOT:
        if (v.kind != CV_INT)
            return false;
        out->kind = CV_INT;
        out->v.i.bits = truncate_int(~v.v.i.bits, e->type);
        out->v.i.is_unsigned = v.v.i.is_unsigned;
        return true;
    case UN_NOT:
        out->kind = CV_INT;
        out->v.i.bits = cv_is_true(&v) ? 0 : 1;
        out->v.i.is_unsigned = false;
        return true;
    }
    return false;
}

static bool fold_binary(Sema *s, Expr *e, ConstVal *out, bool allow_addr)
{
    BinOp op = e->u.bin.op;
    ConstVal a, b;

    /* Pointer arithmetic on address constants. */
    if (ty_is_pointer(e->type)) {
        if (!allow_addr)
            return false;
        if (!const_eval(s, e->u.bin.lhs, &a, true) ||
            !const_eval(s, e->u.bin.rhs, &b, true))
            return false;
        if (a.kind != CV_ADDR || b.kind != CV_INT)
            return false;
        int64_t scale = (int64_t)ty_size(e->type->base);
        *out = a;
        out->v.addr.off += (op == BIN_ADD ? 1 : -1) * (int64_t)b.v.i.bits * scale;
        return true;
    }
    /* Pointer difference is not an address constant; it is not folded here. */
    if (op == BIN_SUB && ty_is_pointer(e->u.bin.lhs->type))
        return false;

    if (!const_eval(s, e->u.bin.lhs, &a, allow_addr))
        return false;
    if (op == BIN_LAND || op == BIN_LOR) {
        bool la = cv_is_true(&a);
        if (op == BIN_LAND && !la) {
            out->kind = CV_INT;
            out->v.i.bits = 0;
            out->v.i.is_unsigned = false;
            return true;
        }
        if (op == BIN_LOR && la) {
            out->kind = CV_INT;
            out->v.i.bits = 1;
            out->v.i.is_unsigned = false;
            return true;
        }
        if (!const_eval(s, e->u.bin.rhs, &b, allow_addr))
            return false;
        out->kind = CV_INT;
        out->v.i.bits = cv_is_true(&b) ? 1 : 0;
        out->v.i.is_unsigned = false;
        return true;
    }
    if (!const_eval(s, e->u.bin.rhs, &b, allow_addr))
        return false;

    bool is_cmp = op == BIN_LT || op == BIN_GT || op == BIN_LE || op == BIN_GE ||
                  op == BIN_EQ || op == BIN_NE;

    if (a.kind == CV_FLOAT || b.kind == CV_FLOAT) {
        double x = cv_to_double(&a), y = cv_to_double(&b);
        if (is_cmp) {
            bool r;
            switch (op) {
            case BIN_LT:
                r = x < y;
                break;
            case BIN_GT:
                r = x > y;
                break;
            case BIN_LE:
                r = x <= y;
                break;
            case BIN_GE:
                r = x >= y;
                break;
            case BIN_EQ:
                r = x == y;
                break;
            default:
                r = x != y;
                break;
            }
            out->kind = CV_INT;
            out->v.i.bits = r ? 1 : 0;
            out->v.i.is_unsigned = false;
            return true;
        }
        double r = 0;
        switch (op) {
        case BIN_ADD:
            r = x + y;
            break;
        case BIN_SUB:
            r = x - y;
            break;
        case BIN_MUL:
            r = x * y;
            break;
        case BIN_DIV:
            if (y == 0.0) {
                diag_report(s->diag, ERR_DIV_ZERO_CONST, e->loc);
                return false;
            }
            r = x / y;
            break;
        default:
            return false;
        }
        out->kind = CV_FLOAT;
        out->v.f = r;
        return true;
    }
    if (a.kind != CV_INT || b.kind != CV_INT)
        return false;

    bool uns = is_cmp ? !ty_is_signed(e->u.bin.lhs->type) : !ty_is_signed(e->type);
    uint64_t x = a.v.i.bits, y = b.v.i.bits;
    int64_t sx = (int64_t)x, sy = (int64_t)y;
    uint64_t r = 0;
    switch (op) {
    case BIN_ADD:
        if (!uns) {
            int64_t sr = sx + sy;
            if ((sx > 0 && sy > 0 && sr < 0) || (sx < 0 && sy < 0 && sr >= 0) ||
                !fits_signed(sr, e->type)) {
                diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
                return false;
            }
        }
        r = x + y;
        break;
    case BIN_SUB:
        if (!uns) {
            int64_t sr = sx - sy;
            if ((sx >= 0 && sy < 0 && sr < 0) || (sx < 0 && sy > 0 && sr >= 0) ||
                !fits_signed(sr, e->type)) {
                diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
                return false;
            }
        }
        r = x - y;
        break;
    case BIN_MUL:
        if (!uns) {
            int64_t sr = sx * sy;
            if (sx != 0 && (sr / sx != sy || (sx == -1 && sy == INT64_MIN)))
                ;
            if ((sx != 0 && (sr / sx != sy)) || !fits_signed(sr, e->type)) {
                diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
                return false;
            }
        }
        r = x * y;
        break;
    case BIN_DIV:
        if (y == 0) {
            diag_report(s->diag, ERR_DIV_ZERO_CONST, e->loc);
            return false;
        }
        if (!uns && sy == -1 && sx == INT64_MIN) {
            diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
            return false;
        }
        r = uns ? x / y : (uint64_t)(sx / sy);
        break;
    case BIN_MOD:
        if (y == 0) {
            diag_report(s->diag, ERR_DIV_ZERO_CONST, e->loc);
            return false;
        }
        if (!uns && sy == -1 && sx == INT64_MIN) {
            diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
            return false;
        }
        r = uns ? x % y : (uint64_t)(sx % sy);
        break;
    case BIN_AND:
        r = x & y;
        break;
    case BIN_XOR:
        r = x ^ y;
        break;
    case BIN_OR:
        r = x | y;
        break;
    case BIN_SHL:
        r = x << (y & 63);
        if (!uns && !fits_signed((int64_t)r, e->type)) {
            diag_report(s->diag, ERR_CONST_OVERFLOW, e->loc);
            return false;
        }
        break;
    case BIN_SHR:
        r = uns ? (x >> (y & 63)) : (uint64_t)(sx >> (y & 63));
        break;
    case BIN_LT:
    case BIN_GT:
    case BIN_LE:
    case BIN_GE:
    case BIN_EQ:
    case BIN_NE: {
        bool c;
        switch (op) {
        case BIN_LT:
            c = uns ? x < y : sx < sy;
            break;
        case BIN_GT:
            c = uns ? x > y : sx > sy;
            break;
        case BIN_LE:
            c = uns ? x <= y : sx <= sy;
            break;
        case BIN_GE:
            c = uns ? x >= y : sx >= sy;
            break;
        case BIN_EQ:
            c = x == y;
            break;
        default:
            c = x != y;
            break;
        }
        out->kind = CV_INT;
        out->v.i.bits = c ? 1 : 0;
        out->v.i.is_unsigned = false;
        return true;
    }
    default:
        return false;
    }
    out->kind = CV_INT;
    out->v.i.bits = is_cmp ? r : truncate_int(r, e->type);
    out->v.i.is_unsigned = !ty_is_signed(e->type);
    return true;
}

bool const_eval(Sema *s, Expr *e, ConstVal *out, bool allow_addr)
{
    if (!e)
        return false;
    if (e->cv.kind != CV_NONE) {
        *out = e->cv;
        return true;
    }
    switch (e->kind) {
    case EX_INT:
        out->kind = CV_INT;
        out->v.i.bits = e->u.num.bits;
        out->v.i.is_unsigned = e->type ? !ty_is_signed(e->type) : false;
        return true;
    case EX_CHAR:
        out->kind = CV_INT;
        out->v.i.bits = (uint64_t)e->u.chr.value;
        out->v.i.is_unsigned = false;
        return true;
    case EX_FLOAT: {
        out->kind = CV_FLOAT;
        if (e->type && e->type->kind == TY_FLOAT) {
            float fl;
            memcpy(&fl, &e->u.num.bits, sizeof fl);
            out->v.f = (double)fl;
        } else {
            memcpy(&out->v.f, &e->u.num.bits, sizeof out->v.f);
        }
        return true;
    }
    case EX_PAREN:
        return const_eval(s, e->u.paren.inner, out, allow_addr);
    case EX_IDENT: {
        Decl *d = e->u.ident.decl;
        if (d->kind == DK_ENUM_CONST) {
            out->kind = CV_INT;
            out->v.i.bits = (uint64_t)d->enum_value;
            out->v.i.is_unsigned = false;
            return true;
        }
        /* Only a function designator is a constant; reading the value of an
           object never is. */
        if (d->kind == DK_FUNC && allow_addr)
            return eval_lvalue_addr(s, e, out);
        return false;
    }
    case EX_STRING:
        if (!allow_addr)
            return false;
        return eval_lvalue_addr(s, e, out);
    case EX_CAST:
    case EX_IMPLICIT: {
        Expr *op = e->kind == EX_CAST ? e->u.cast.operand : e->u.imp.operand;
        ImplicitKind ik = e->kind == EX_CAST ? IC_ASSIGN : e->u.imp.ik;
        if (ik == IC_ARRAY_DECAY || ik == IC_FUNC_DECAY) {
            if (!allow_addr)
                return false;
            return eval_lvalue_addr(s, op, out);
        }
        ConstVal v;
        if (!const_eval(s, op, &v, allow_addr))
            return false;
        if (ik == IC_TO_BOOL) {
            out->kind = CV_INT;
            out->v.i.bits = cv_is_true(&v) ? 1 : 0;
            out->v.i.is_unsigned = false;
            return true;
        }
        if (ik == IC_LVALUE) {
            *out = v;
            return true;
        }
        return cv_convert(s, &v, e->type, out);
    }
    case EX_UNARY:
        return fold_unary(s, e, out, allow_addr);
    case EX_BINARY:
        return fold_binary(s, e, out, allow_addr);
    case EX_COND: {
        ConstVal c;
        if (!const_eval(s, e->u.cond.cond, &c, allow_addr))
            return false;
        return const_eval(s, cv_is_true(&c) ? e->u.cond.then_ : e->u.cond.else_, out,
                          allow_addr);
    }
    case EX_ADDR:
        if (!allow_addr)
            return false;
        return eval_lvalue_addr(s, e->u.addr.operand, out);
    default:
        return false;
    }
}

bool const_eval_int(Sema *s, Expr *e, int64_t *out)
{
    if (!e || !ty_is_integer(e->type))
        return false;
    ConstVal cv;
    if (!const_eval(s, e, &cv, false))
        return false;
    if (cv.kind != CV_INT)
        return false;
    *out = (int64_t)cv.v.i.bits;
    return true;
}

bool const_eval_addr(Sema *s, Expr *e, ConstVal *out)
{
    ConstVal cv;
    if (!const_eval(s, e, &cv, true))
        return false;
    if (cv.kind != CV_ADDR)
        return false;
    *out = cv;
    return true;
}
