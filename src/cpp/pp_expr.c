/* Evaluation of #if controlling expressions.
 *
 * Arithmetic is done in 64-bit signed or unsigned integers standing in for
 * intmax_t and uintmax_t. Operands that the language says are not evaluated
 * (the right side of && and || when the left side decides the result, and
 * the branch of ?: that is not selected) are parsed in quiet mode: they are
 * still checked for syntax, but no diagnostic is emitted. */

#include "cpp/cpp.h"

#include "lex/lexer.h"

typedef struct Val {
    uint64_t v;
    bool     u; /* unsigned */
} Val;

typedef struct Ev {
    Diag   *diag;
    Token  *t;
    size_t  n;
    size_t  i;
    SrcLoc  loc;
    bool    err;
    bool    quiet;
} Ev;

static Val ev_cond(Ev *e);
static Val ev_binary(Ev *e, int min_prec);

static Val ev_zero(void)
{
    Val v;
    v.v = 0;
    v.u = false;
    return v;
}

static bool ev_at(const Ev *e, Punct p)
{
    return e->i < e->n && token_is(&e->t[e->i], p);
}

static bool ev_eat(Ev *e, Punct p)
{
    if (ev_at(e, p)) {
        e->i++;
        return true;
    }
    return false;
}

static void ev_error(Ev *e, DiagId id, SrcLoc loc)
{
    if (e->quiet)
        return;
    diag_report(e->diag, id, loc);
    e->err = true;
}

static Val ev_primary(Ev *e)
{
    if (e->i >= e->n) {
        ev_error(e, ERR_CPP_EXPR, e->loc);
        return ev_zero();
    }
    Token *t = &e->t[e->i];
    Diag *d = e->quiet ? NULL : e->diag;

    if (token_is(t, P_LPAREN)) {
        e->i++;
        Val v = ev_cond(e);
        if (!ev_eat(e, P_RPAREN))
            ev_error(e, ERR_CPP_EXPR_PAREN, t->loc);
        return v;
    }
    if (t->kind == TK_NUMBER) {
        uint64_t bits = 0;
        LitKind k = LIT_INT;
        lex_number_value(d, t, &bits, &k);
        if (k == LIT_FLOAT || k == LIT_DOUBLE || k == LIT_LDOUBLE) {
            ev_error(e, ERR_CPP_EXPR, t->loc);
            e->i++;
            return ev_zero();
        }
        e->i++;
        Val v;
        v.v = bits;
        v.u = k == LIT_UINT || k == LIT_ULONG || k == LIT_ULLONG;
        return v;
    }
    if (t->kind == TK_CHAR) {
        int64_t cv = 0;
        bool w = false;
        lex_char_value(d, t, &cv, &w);
        e->i++;
        Val v;
        v.v = (uint64_t)cv;
        v.u = false;
        return v;
    }
    if (t->kind == TK_IDENT) {
        e->i++;
        return ev_zero();
    }
    ev_error(e, ERR_CPP_EXPR, t->loc);
    e->i++;
    return ev_zero();
}

static Val ev_unary(Ev *e)
{
    if (ev_eat(e, P_PLUS))
        return ev_unary(e);
    if (ev_eat(e, P_MINUS)) {
        Val v = ev_unary(e);
        v.v = (uint64_t)(-(int64_t)v.v);
        return v;
    }
    if (ev_eat(e, P_TILDE)) {
        Val v = ev_unary(e);
        v.v = ~v.v;
        return v;
    }
    if (ev_eat(e, P_BANG)) {
        Val v = ev_unary(e);
        Val r;
        r.v = v.v == 0;
        r.u = false;
        return r;
    }
    return ev_primary(e);
}

static int ev_prec(Punct p)
{
    switch (p) {
    case P_OROR:
        return 1;
    case P_ANDAND:
        return 2;
    case P_PIPE:
        return 3;
    case P_CARET:
        return 4;
    case P_AMP:
        return 5;
    case P_EQEQ:
    case P_NE:
        return 6;
    case P_LT:
    case P_GT:
    case P_LE:
    case P_GE:
        return 7;
    case P_SHL:
    case P_SHR:
        return 8;
    case P_PLUS:
    case P_MINUS:
        return 9;
    case P_STAR:
    case P_SLASH:
    case P_PERCENT:
        return 10;
    default:
        return 0;
    }
}

static Val ev_apply(Ev *e, Punct op, Val a, Val b, SrcLoc loc)
{
    Val r;
    r.v = 0;
    r.u = false;
    bool u = a.u || b.u;
    int64_t sa = (int64_t)a.v, sb = (int64_t)b.v;

    switch (op) {
    case P_PIPE:
        r.v = a.v | b.v;
        r.u = u;
        return r;
    case P_CARET:
        r.v = a.v ^ b.v;
        r.u = u;
        return r;
    case P_AMP:
        r.v = a.v & b.v;
        r.u = u;
        return r;
    case P_EQEQ:
        r.v = a.v == b.v;
        return r;
    case P_NE:
        r.v = a.v != b.v;
        return r;
    case P_LT:
        r.v = u ? a.v < b.v : sa < sb;
        return r;
    case P_GT:
        r.v = u ? a.v > b.v : sa > sb;
        return r;
    case P_LE:
        r.v = u ? a.v <= b.v : sa <= sb;
        return r;
    case P_GE:
        r.v = u ? a.v >= b.v : sa >= sb;
        return r;
    case P_SHL:
        r.v = a.v << (b.v & 63);
        r.u = a.u;
        return r;
    case P_SHR:
        r.v = a.u ? (a.v >> (b.v & 63)) : (uint64_t)(sa >> (b.v & 63));
        r.u = a.u;
        return r;
    case P_PLUS:
        r.v = a.v + b.v;
        r.u = u;
        return r;
    case P_MINUS:
        r.v = a.v - b.v;
        r.u = u;
        return r;
    case P_STAR:
        r.v = a.v * b.v;
        r.u = u;
        return r;
    case P_SLASH:
        if (b.v == 0) {
            ev_error(e, ERR_CPP_DIV_ZERO, loc);
            return ev_zero();
        }
        r.v = u ? a.v / b.v : (uint64_t)(sa / sb);
        r.u = u;
        return r;
    case P_PERCENT:
        if (b.v == 0) {
            ev_error(e, ERR_CPP_DIV_ZERO, loc);
            return ev_zero();
        }
        r.v = u ? a.v % b.v : (uint64_t)(sa % sb);
        r.u = u;
        return r;
    default:
        return ev_zero();
    }
}

static Val ev_binary_quiet(Ev *e, int min_prec, bool quiet)
{
    bool saved = e->quiet;
    e->quiet = quiet;
    Val v = ev_binary(e, min_prec);
    e->quiet = saved;
    return v;
}

static Val ev_binary(Ev *e, int min_prec)
{
    Val lhs = ev_unary(e);
    for (;;) {
        if (e->i >= e->n)
            break;
        Token *t = &e->t[e->i];
        if (t->kind != TK_PUNCT)
            break;
        int prec = ev_prec((Punct)t->id);
        if (prec == 0 || prec < min_prec)
            break;
        Punct op = (Punct)t->id;
        e->i++;

        if (op == P_OROR) {
            bool l = lhs.v != 0;
            Val rhs = ev_binary_quiet(e, prec + 1, l || e->quiet);
            Val r;
            r.v = l || rhs.v != 0;
            r.u = false;
            lhs = r;
            continue;
        }
        if (op == P_ANDAND) {
            bool l = lhs.v != 0;
            Val rhs = ev_binary_quiet(e, prec + 1, !l || e->quiet);
            Val r;
            r.v = l && rhs.v != 0;
            r.u = false;
            lhs = r;
            continue;
        }
        Val rhs = ev_binary(e, prec + 1);
        lhs = ev_apply(e, op, lhs, rhs, t->loc);
    }
    return lhs;
}

static Val ev_cond_quiet(Ev *e, bool quiet)
{
    bool saved = e->quiet;
    e->quiet = quiet;
    Val v = ev_cond(e);
    e->quiet = saved;
    return v;
}

static Val ev_cond(Ev *e)
{
    Val c = ev_binary(e, 1);
    if (!ev_at(e, P_QUESTION))
        return c;
    e->i++;
    bool take_then = c.v != 0;
    Val a = ev_cond_quiet(e, !take_then || e->quiet);
    if (!ev_eat(e, P_COLON))
        ev_error(e, ERR_CPP_EXPR_PAREN, e->i < e->n ? e->t[e->i].loc : e->loc);
    Val b = ev_cond_quiet(e, take_then || e->quiet);
    Val r = take_then ? a : b;
    r.u = a.u || b.u;
    return r;
}

bool cpp_eval_cond(Cpp *cpp, Token *toks, size_t n, SrcLoc loc, bool *result)
{
    Ev e;
    e.diag = cpp_diag(cpp);
    e.t = toks;
    e.n = n;
    e.i = 0;
    e.loc = loc;
    e.err = false;
    e.quiet = false;
    Val v = ev_cond(&e);
    if (e.i < e.n)
        ev_error(&e, ERR_CPP_EXPR, toks[e.i].loc);
    *result = v.v != 0;
    return !e.err;
}
