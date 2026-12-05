#include "parse/parser.h"

#include <string.h>

static Expr *parse_binary(Parser *p, int min_prec);
static Expr *parse_primary(Parser *p);
static Expr *parse_postfix_ops(Parser *p, Expr *e);

/* ---- literals ---- */

static Expr *p_make_number(Parser *p, Token *t)
{
    switch ((LitKind)t->lit) {
    case LIT_FLOAT:
    case LIT_DOUBLE:
    case LIT_LDOUBLE: {
        Expr *e = ast_expr(p->arena, EX_FLOAT, t->loc);
        e->u.num.bits = t->v.num;
        e->type = t->lit == LIT_FLOAT  ? ty_basic(TY_FLOAT)
                  : t->lit == LIT_DOUBLE ? ty_basic(TY_DOUBLE)
                                         : ty_basic(TY_LDOUBLE);
        return e;
    }
    default: {
        Expr *e = ast_expr(p->arena, EX_INT, t->loc);
        e->u.num.bits = t->v.num;
        switch ((LitKind)t->lit) {
        case LIT_UINT:
            e->type = ty_basic(TY_UINT);
            break;
        case LIT_LONG:
            e->type = ty_basic(TY_LONG);
            break;
        case LIT_ULONG:
            e->type = ty_basic(TY_ULONG);
            break;
        case LIT_LLONG:
            e->type = ty_basic(TY_LLONG);
            break;
        case LIT_ULLONG:
            e->type = ty_basic(TY_ULLONG);
            break;
        default:
            e->type = ty_basic(TY_INT);
            break;
        }
        return e;
    }
    }
}

static Expr *p_make_char(Parser *p, Token *t)
{
    Expr *e = ast_expr(p->arena, EX_CHAR, t->loc);
    e->u.chr.value = t->v.chr;
    e->type = t->lit == LIT_WCHAR ? ty_basic(TY_INT) : ty_basic(TY_INT);
    return e;
}

static Expr *p_make_string(Parser *p, Token *t)
{
    Expr *e = ast_expr(p->arena, EX_STRING, t->loc);
    bool wide = (t->flags & TF_WIDE) != 0;
    e->u.str.data = t->v.str.data;
    e->u.str.len = t->v.str.len;
    e->u.str.wide = wide;
    e->type = wide ? ty_array(p->arena, ty_basic(TY_INT), t->v.str.len / 4)
                   : ty_array(p->arena, ty_basic(TY_CHAR), t->v.str.len);
    e->is_lvalue = true;
    vec_push_val(&p->tu->strings, Expr *, e);
    return e;
}

/* ---- builtins ---- */

static bool p_builtin_kind(const char *name, BuiltinKind *out)
{
    static const struct {
        const char *name;
        BuiltinKind kind;
    } table[] = {
        { "__builtin_va_start", BUILTIN_VA_START },
        { "__builtin_va_arg", BUILTIN_VA_ARG },
        { "__builtin_va_end", BUILTIN_VA_END },
        { "__builtin_va_copy", BUILTIN_VA_COPY },
        { "__builtin_inff", BUILTIN_INFF },
        { "__builtin_nanf", BUILTIN_NANF },
        { "__builtin_huge_val", BUILTIN_HUGE_VAL },
    };
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++)
        if (strcmp(name, table[i].name) == 0) {
            *out = table[i].kind;
            return true;
        }
    return false;
}

static Expr *parse_builtin(Parser *p, Token *name_tok, BuiltinKind kind)
{
    Expr *e = ast_expr(p->arena, EX_BUILTIN, name_tok->loc);
    e->u.builtin.kind = kind;
    if (!p_expect(p, P_LPAREN))
        return e;
    switch (kind) {
    case BUILTIN_VA_START:
        e->u.builtin.ap = parse_assignment(p);
        p_expect(p, P_COMMA);
        e->u.builtin.src = parse_assignment(p);
        break;
    case BUILTIN_VA_ARG:
        e->u.builtin.ap = parse_assignment(p);
        p_expect(p, P_COMMA);
        e->u.builtin.arg_type = parse_type_name(p);
        if (!e->u.builtin.arg_type)
            p_expect_desc(p, "a type name");
        break;
    case BUILTIN_VA_END:
        e->u.builtin.ap = parse_assignment(p);
        break;
    case BUILTIN_VA_COPY:
        e->u.builtin.ap = parse_assignment(p);
        p_expect(p, P_COMMA);
        e->u.builtin.src = parse_assignment(p);
        break;
    case BUILTIN_INFF:
    case BUILTIN_HUGE_VAL:
        break;
    case BUILTIN_NANF:
        if (!p_is(p, P_RPAREN))
            parse_assignment(p);
        break;
    }
    p_expect(p, P_RPAREN);
    return e;
}

static Expr *p_make_poison(Parser *p, SrcLoc loc)
{
    Expr *e = ast_expr(p->arena, EX_POISON, loc);
    e->type = ty_basic(TY_INT);
    return e;
}

static Expr *parse_ident(Parser *p, Token *t)
{
    Decl *d = scope_lookup(p->scope, t->text);
    if (!d) {
        if (p_is(p, P_LPAREN))
            p_error_at(p, t->loc, ERR_IMPLICIT_FUNC, t->text);
        else
            p_error_at(p, t->loc, ERR_UNDECLARED, t->text);
        return p_make_poison(p, t->loc);
    }
    d->is_used = true;
    Expr *e = ast_expr(p->arena, EX_IDENT, t->loc);
    e->u.ident.decl = d;
    return e;
}

/* ---- primary and postfix ---- */

static Expr *parse_primary(Parser *p)
{
    Token *t = p_cur(p);
    switch (t->kind) {
    case TK_IDENT: {
        if (t->id != 0) {
            p_expect_desc(p, "an expression");
            p_advance(p);
            return p_make_poison(p, t->loc);
        }
        BuiltinKind bk;
        if (p_builtin_kind(t->text, &bk)) {
            p_advance(p);
            return parse_builtin(p, t, bk);
        }
        p_advance(p);
        return parse_ident(p, t);
    }
    case TK_NUMBER:
        p_advance(p);
        return p_make_number(p, t);
    case TK_CHAR:
        p_advance(p);
        return p_make_char(p, t);
    case TK_STRING:
        p_advance(p);
        return p_make_string(p, t);
    case TK_PUNCT:
        if (t->id == P_LPAREN) {
            p_advance(p);
            Expr *inner = parse_expression(p);
            p_expect(p, P_RPAREN);
            Expr *e = ast_expr(p->arena, EX_PAREN, t->loc);
            e->u.paren.inner = inner;
            return e;
        }
        break;
    default:
        break;
    }
    p_expect_desc(p, "an expression");
    p_advance(p);
    return p_make_poison(p, t->loc);
}

static Expr *parse_postfix_ops(Parser *p, Expr *e)
{
    for (;;) {
        if (p_is(p, P_LBRACKET)) {
            SrcLoc loc = p_cur(p)->loc;
            p_advance(p);
            Expr *index = parse_expression(p);
            p_expect(p, P_RBRACKET);
            Expr *n = ast_expr(p->arena, EX_SUBSCRIPT, loc);
            n->u.sub.base = e;
            n->u.sub.index = index;
            e = n;
            continue;
        }
        if (p_is(p, P_LPAREN)) {
            SrcLoc loc = p_cur(p)->loc;
            p_advance(p);
            Vec args;
            vec_init(&args, p->arena, sizeof(Expr *));
            if (!p_is(p, P_RPAREN)) {
                for (;;) {
                    Expr *a = parse_assignment(p);
                    vec_push_val(&args, Expr *, a);
                    if (!p_eat(p, P_COMMA))
                        break;
                }
            }
            p_expect(p, P_RPAREN);
            Expr *n = ast_expr(p->arena, EX_CALL, loc);
            n->u.call.callee = e;
            n->u.call.args = vec_data(&args, Expr *);
            n->u.call.nargs = vec_len(&args);
            e = n;
            continue;
        }
        if (p_is(p, P_DOT) || p_is(p, P_ARROW)) {
            bool arrow = p_is(p, P_ARROW);
            SrcLoc loc = p_cur(p)->loc;
            p_advance(p);
            if (p_cur(p)->kind != TK_IDENT || p_cur(p)->id != 0) {
                p_expect_desc(p, "a member name");
                break;
            }
            Expr *n = ast_expr(p->arena, EX_MEMBER, loc);
            n->u.member.base = e;
            n->u.member.name = p_cur(p)->text;
            n->u.member.is_arrow = arrow;
            p_advance(p);
            e = n;
            continue;
        }
        if (p_is(p, P_INC) || p_is(p, P_DEC)) {
            Expr *n = ast_expr(p->arena, EX_POSTFIX, p_cur(p)->loc);
            n->u.postfix.is_inc = p_is(p, P_INC);
            n->u.postfix.is_prefix = false;
            n->u.postfix.operand = e;
            p_advance(p);
            e = n;
            continue;
        }
        break;
    }
    return e;
}

Expr *parse_postfix(Parser *p)
{
    return parse_postfix_ops(p, parse_primary(p));
}

/* ---- unary, cast, binary ---- */

/* Speculatively parses "( type-name )". The current token must be '('. On
   success the current token is the closing ')'. */
bool p_try_type_name(Parser *p, Type **out)
{
    size_t save_pos = p->pos;
    Scope *save_scope = p->scope;
    unsigned save_errs = p->diag->n_errors;
    unsigned save_warns = p->diag->n_warnings;
    size_t save_entries = vec_len(&p->diag->entries);
    bool save_quiet = p->quiet;

    p_advance(p); /* '(' */
    p->quiet = true;
    Type *ty = parse_type_name(p);
    bool ok = ty != NULL && p_is(p, P_RPAREN);
    p->quiet = save_quiet;

    if (!ok) {
        p->pos = save_pos;
        p->scope = save_scope;
        p->diag->n_errors = save_errs;
        p->diag->n_warnings = save_warns;
        p->diag->entries.len = save_entries;
        return false;
    }
    *out = ty;
    return true;
}

Expr *parse_unary(Parser *p)
{
    Token *t = p_cur(p);
    if (t->kind == TK_PUNCT) {
        switch ((Punct)t->id) {
        case P_INC:
        case P_DEC: {
            p_advance(p);
            Expr *operand = parse_unary(p);
            Expr *e = ast_expr(p->arena, EX_POSTFIX, t->loc);
            e->u.postfix.is_inc = t->id == P_INC;
            e->u.postfix.is_prefix = true;
            e->u.postfix.operand = operand;
            return e;
        }
        case P_AMP: {
            p_advance(p);
            Expr *e = ast_expr(p->arena, EX_ADDR, t->loc);
            e->u.addr.operand = parse_cast(p);
            return e;
        }
        case P_STAR: {
            p_advance(p);
            Expr *e = ast_expr(p->arena, EX_DEREF, t->loc);
            e->u.addr.operand = parse_cast(p);
            return e;
        }
        case P_PLUS:
        case P_MINUS:
        case P_TILDE:
        case P_BANG: {
            UnOp op = t->id == P_PLUS    ? UN_PLUS
                      : t->id == P_MINUS ? UN_MINUS
                      : t->id == P_TILDE ? UN_BITNOT
                                         : UN_NOT;
            p_advance(p);
            Expr *e = ast_expr(p->arena, EX_UNARY, t->loc);
            e->u.un.op = op;
            e->u.un.operand = parse_cast(p);
            return e;
        }
        default:
            break;
        }
    }
    if (p_is_kw(p, KW_SIZEOF)) {
        SrcLoc loc = t->loc;
        p_advance(p);
        Expr *e = ast_expr(p->arena, EX_SIZEOF, loc);
        Type *ty = NULL;
        if (p_is(p, P_LPAREN) && p_try_type_name(p, &ty)) {
            p_advance(p); /* ')' */
            e->u.szof.ty = ty;
            e->u.szof.operand = NULL;
            return e;
        }
        e->u.szof.ty = NULL;
        e->u.szof.operand = parse_unary(p);
        return e;
    }
    return parse_postfix(p);
}

Expr *parse_cast(Parser *p)
{
    if (p_is(p, P_LPAREN)) {
        Type *ty = NULL;
        if (p_try_type_name(p, &ty)) {
            SrcLoc loc = p_cur(p)->loc; /* ')' */
            p_advance(p);
            if (p_is(p, P_LBRACE)) {
                Init *init = parse_initializer(p);
                Expr *e = ast_expr(p->arena, EX_COMPOUND_LIT, loc);
                e->u.clit.ty = ty;
                e->u.clit.init = init;
                return parse_postfix_ops(p, e);
            }
            Expr *operand = parse_cast(p);
            Expr *e = ast_expr(p->arena, EX_CAST, loc);
            e->u.cast.ty = ty;
            e->u.cast.operand = operand;
            return e;
        }
    }
    return parse_unary(p);
}

static int bin_prec(Punct pu)
{
    switch (pu) {
    case P_STAR:
    case P_SLASH:
    case P_PERCENT:
        return 10;
    case P_PLUS:
    case P_MINUS:
        return 9;
    case P_SHL:
    case P_SHR:
        return 8;
    case P_LT:
    case P_GT:
    case P_LE:
    case P_GE:
        return 7;
    case P_EQEQ:
    case P_NE:
        return 6;
    case P_AMP:
        return 5;
    case P_CARET:
        return 4;
    case P_PIPE:
        return 3;
    case P_ANDAND:
        return 2;
    case P_OROR:
        return 1;
    default:
        return 0;
    }
}

static BinOp bin_op(Punct pu)
{
    switch (pu) {
    case P_STAR:
        return BIN_MUL;
    case P_SLASH:
        return BIN_DIV;
    case P_PERCENT:
        return BIN_MOD;
    case P_PLUS:
        return BIN_ADD;
    case P_MINUS:
        return BIN_SUB;
    case P_SHL:
        return BIN_SHL;
    case P_SHR:
        return BIN_SHR;
    case P_LT:
        return BIN_LT;
    case P_GT:
        return BIN_GT;
    case P_LE:
        return BIN_LE;
    case P_GE:
        return BIN_GE;
    case P_EQEQ:
        return BIN_EQ;
    case P_NE:
        return BIN_NE;
    case P_AMP:
        return BIN_AND;
    case P_CARET:
        return BIN_XOR;
    case P_PIPE:
        return BIN_OR;
    case P_ANDAND:
        return BIN_LAND;
    default:
        return BIN_LOR;
    }
}

static Expr *parse_binary(Parser *p, int min_prec)
{
    Expr *lhs = parse_cast(p);
    for (;;) {
        Token *t = p_cur(p);
        if (t->kind != TK_PUNCT)
            break;
        int prec = bin_prec((Punct)t->id);
        if (prec == 0 || prec < min_prec)
            break;
        BinOp op = bin_op((Punct)t->id);
        SrcLoc loc = t->loc;
        p_advance(p);
        Expr *rhs = parse_binary(p, prec + 1);
        Expr *e = ast_expr(p->arena, EX_BINARY, loc);
        e->u.bin.op = op;
        e->u.bin.lhs = lhs;
        e->u.bin.rhs = rhs;
        lhs = e;
    }
    return lhs;
}

Expr *parse_cond(Parser *p)
{
    Expr *cond = parse_binary(p, 1);
    if (!p_is(p, P_QUESTION))
        return cond;
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    Expr *then_ = parse_expression(p);
    p_expect(p, P_COLON);
    Expr *else_ = parse_cond(p);
    Expr *e = ast_expr(p->arena, EX_COND, loc);
    e->u.cond.cond = cond;
    e->u.cond.then_ = then_;
    e->u.cond.else_ = else_;
    return e;
}

Expr *parse_assignment(Parser *p)
{
    Expr *lhs = parse_cond(p);
    AssignOp op;
    switch (p_cur(p)->kind == TK_PUNCT ? (Punct)p_cur(p)->id : P_NONE) {
    case P_ASSIGN:
        op = ASG_ASSIGN;
        break;
    case P_ADD_ASSIGN:
        op = ASG_ADD;
        break;
    case P_SUB_ASSIGN:
        op = ASG_SUB;
        break;
    case P_MUL_ASSIGN:
        op = ASG_MUL;
        break;
    case P_DIV_ASSIGN:
        op = ASG_DIV;
        break;
    case P_MOD_ASSIGN:
        op = ASG_MOD;
        break;
    case P_SHL_ASSIGN:
        op = ASG_SHL;
        break;
    case P_SHR_ASSIGN:
        op = ASG_SHR;
        break;
    case P_AND_ASSIGN:
        op = ASG_AND;
        break;
    case P_XOR_ASSIGN:
        op = ASG_XOR;
        break;
    case P_OR_ASSIGN:
        op = ASG_OR;
        break;
    default:
        return lhs;
    }
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    Expr *rhs = parse_assignment(p);
    Expr *e = ast_expr(p->arena, EX_ASSIGN, loc);
    e->u.assign.op = op;
    e->u.assign.lhs = lhs;
    e->u.assign.rhs = rhs;
    return e;
}

Expr *parse_expression(Parser *p)
{
    Expr *e = parse_assignment(p);
    while (p_is(p, P_COMMA)) {
        SrcLoc loc = p_cur(p)->loc;
        p_advance(p);
        Expr *rhs = parse_assignment(p);
        Expr *n = ast_expr(p->arena, EX_COMMA, loc);
        n->u.comma.lhs = e;
        n->u.comma.rhs = rhs;
        e = n;
    }
    return e;
}
