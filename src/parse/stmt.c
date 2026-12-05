#include "parse/parser.h"

#include <string.h>

static Stmt *parse_block_item(Parser *p);

static Stmt *parse_if(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_LPAREN);
    Expr *cond = parse_expression(p);
    p_expect(p, P_RPAREN);
    Stmt *then_ = parse_statement(p);
    Stmt *else_ = NULL;
    if (p_is_kw(p, KW_ELSE)) {
        p_advance(p);
        else_ = parse_statement(p);
    }
    Stmt *s = ast_stmt(p->arena, ST_IF, loc);
    s->u.if_.cond = cond;
    s->u.if_.then_ = then_;
    s->u.if_.else_ = else_;
    return s;
}

static Stmt *parse_while(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_LPAREN);
    Expr *cond = parse_expression(p);
    p_expect(p, P_RPAREN);
    p->loop_depth++;
    Stmt *body = parse_statement(p);
    p->loop_depth--;
    Stmt *s = ast_stmt(p->arena, ST_WHILE, loc);
    s->u.loop.cond = cond;
    s->u.loop.body = body;
    return s;
}

static Stmt *parse_do(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p->loop_depth++;
    Stmt *body = parse_statement(p);
    p->loop_depth--;
    if (!p_is_kw(p, KW_WHILE)) {
        p_expect_desc(p, "'while'");
    } else {
        p_advance(p);
    }
    p_expect(p, P_LPAREN);
    Expr *cond = parse_expression(p);
    p_expect(p, P_RPAREN);
    p_expect(p, P_SEMI);
    Stmt *s = ast_stmt(p->arena, ST_DO, loc);
    s->u.loop.cond = cond;
    s->u.loop.body = body;
    return s;
}

static Stmt *parse_for(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_LPAREN);

    Scope *outer = p->scope;
    p->scope = scope_push(p->arena, outer, false);

    Stmt *init = NULL;
    if (p_eat(p, P_SEMI)) {
        /* no initialisation */
    } else if (p_starts_declaration(p)) {
        Vec decls;
        vec_init(&decls, p->arena, sizeof(Decl *));
        bool is_def = false;
        parse_declaration(p, false, &is_def, &decls);
        init = ast_stmt(p->arena, ST_DECL, loc);
        init->u.decl.decls = vec_data(&decls, Decl *);
        init->u.decl.n = vec_len(&decls);
    } else {
        Expr *e = parse_expression(p);
        p_expect(p, P_SEMI);
        init = ast_stmt(p->arena, ST_EXPR, loc);
        init->u.expr.e = e;
    }

    Expr *cond = NULL;
    if (!p_is(p, P_SEMI))
        cond = parse_expression(p);
    p_expect(p, P_SEMI);
    Expr *step = NULL;
    if (!p_is(p, P_RPAREN))
        step = parse_expression(p);
    p_expect(p, P_RPAREN);

    p->loop_depth++;
    Stmt *body = parse_statement(p);
    p->loop_depth--;
    p->scope = outer;

    Stmt *s = ast_stmt(p->arena, ST_FOR, loc);
    s->u.for_.init = init;
    s->u.for_.cond = cond;
    s->u.for_.step = step;
    s->u.for_.body = body;
    return s;
}

static Stmt *parse_switch(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_LPAREN);
    Expr *cond = parse_expression(p);
    p_expect(p, P_RPAREN);

    Stmt *s = ast_stmt(p->arena, ST_SWITCH, loc);
    s->u.switch_.cond = cond;

    SwitchCtx ctx;
    ctx.cases = NULL;
    ctx.last_case = NULL;
    ctx.default_ = NULL;
    ctx.parent = p->cur_switch;
    p->cur_switch = &ctx;
    p->switch_depth++;
    s->u.switch_.body = parse_statement(p);
    p->switch_depth--;
    p->cur_switch = ctx.parent;

    s->u.switch_.cases = ctx.cases;
    s->u.switch_.default_ = ctx.default_;
    return s;
}

static Stmt *parse_case(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    Expr *value = parse_cond(p);
    p_expect(p, P_COLON);
    Stmt *s = ast_stmt(p->arena, ST_CASE, loc);
    s->u.case_.value_expr = value;
    s->u.case_.stmt = parse_statement(p);
    if (!p->cur_switch) {
        p_error_at(p, loc, ERR_CASE_OUTSIDE);
        return s;
    }
    CaseLabel *cl = (CaseLabel *)arena_alloc(p->arena, sizeof(CaseLabel), 8);
    cl->loc = loc;
    cl->value_expr = value;
    cl->stmt = s;
    if (p->cur_switch->last_case)
        p->cur_switch->last_case->next = cl;
    else
        p->cur_switch->cases = cl;
    p->cur_switch->last_case = cl;
    return s;
}

static Stmt *parse_default(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_COLON);
    Stmt *s = ast_stmt(p->arena, ST_DEFAULT, loc);
    s->u.default_.stmt = parse_statement(p);
    if (!p->cur_switch) {
        p_error_at(p, loc, ERR_DEFAULT_OUTSIDE);
        return s;
    }
    if (p->cur_switch->default_) {
        p_error_at(p, loc, ERR_DUP_DEFAULT);
        return s;
    }
    CaseLabel *cl = (CaseLabel *)arena_alloc(p->arena, sizeof(CaseLabel), 8);
    cl->loc = loc;
    cl->is_default = true;
    cl->stmt = s;
    p->cur_switch->default_ = cl;
    return s;
}

static Stmt *parse_label(Parser *p)
{
    Token *t = p_cur(p);
    SrcLoc loc = t->loc;
    const char *name = t->text;
    p_advance(p);
    p_advance(p); /* ':' */
    for (size_t i = 0; i < vec_len(&p->labels); i++)
        if (vec_get(&p->labels, const char *, i) == name) {
            p_error_at(p, loc, ERR_DUP_LABEL, name);
            break;
        }
    vec_push_val(&p->labels, const char *, name);
    Stmt *s = ast_stmt(p->arena, ST_LABEL, loc);
    s->u.label.name = name;
    if (p_is(p, P_RBRACE)) {
        /* A label must be followed by a statement. */
        p_expect_desc(p, "a statement");
        s->u.label.stmt = ast_stmt(p->arena, ST_NULL, loc);
        return s;
    }
    s->u.label.stmt = parse_statement(p);
    return s;
}

static Stmt *parse_goto(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    Stmt *s = ast_stmt(p->arena, ST_GOTO, loc);
    if (p_cur(p)->kind != TK_IDENT || p_cur(p)->id != 0) {
        p_expect_desc(p, "a label name");
        s->u.goto_.name = "";
    } else {
        s->u.goto_.name = p_cur(p)->text;
        vec_push_val(&p->gotos, const char *, s->u.goto_.name);
        p_advance(p);
    }
    p_expect(p, P_SEMI);
    return s;
}

static Stmt *parse_break(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_SEMI);
    if (p->loop_depth == 0 && p->switch_depth == 0)
        p_error_at(p, loc, ERR_BREAK_OUTSIDE);
    return ast_stmt(p->arena, ST_BREAK, loc);
}

static Stmt *parse_continue(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    p_expect(p, P_SEMI);
    if (p->loop_depth == 0)
        p_error_at(p, loc, ERR_CONTINUE_OUTSIDE);
    return ast_stmt(p->arena, ST_CONTINUE, loc);
}

static Stmt *parse_return(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;
    p_advance(p);
    Expr *value = NULL;
    if (!p_is(p, P_SEMI))
        value = parse_expression(p);
    p_expect(p, P_SEMI);
    Stmt *s = ast_stmt(p->arena, ST_RETURN, loc);
    s->u.ret.value = value;
    return s;
}

Stmt *parse_statement(Parser *p)
{
    Token *t = p_cur(p);
    if (t->kind == TK_IDENT && t->id != 0) {
        switch ((Keyword)t->id) {
        case KW_IF:
            return parse_if(p);
        case KW_WHILE:
            return parse_while(p);
        case KW_DO:
            return parse_do(p);
        case KW_FOR:
            return parse_for(p);
        case KW_SWITCH:
            return parse_switch(p);
        case KW_CASE:
            return parse_case(p);
        case KW_DEFAULT:
            return parse_default(p);
        case KW_GOTO:
            return parse_goto(p);
        case KW_BREAK:
            return parse_break(p);
        case KW_CONTINUE:
            return parse_continue(p);
        case KW_RETURN:
            return parse_return(p);
        default:
            break;
        }
    }
    if (t->kind == TK_IDENT && token_is(p_peek(p, 1), P_COLON))
        return parse_label(p);
    if (p_is(p, P_LBRACE))
        return parse_compound_in(p, NULL);
    if (p_is(p, P_SEMI)) {
        p_advance(p);
        return ast_stmt(p->arena, ST_NULL, t->loc);
    }
    Expr *e = parse_expression(p);
    p_expect(p, P_SEMI);
    Stmt *s = ast_stmt(p->arena, ST_EXPR, t->loc);
    s->u.expr.e = e;
    return s;
}

static Stmt *parse_block_item(Parser *p)
{
    Token *t = p_cur(p);
    if (t->kind == TK_IDENT && token_is(p_peek(p, 1), P_COLON))
        return parse_statement(p); /* a label, even for a typedef name */
    if (p_starts_declaration(p)) {
        Vec decls;
        vec_init(&decls, p->arena, sizeof(Decl *));
        bool is_def = false;
        parse_declaration(p, false, &is_def, &decls);
        if (is_def)
            p_error(p, ERR_UNEXPECTED_TOKEN, "a declaration",
                    token_desc(p_cur(p), p->arena));
        Stmt *s = ast_stmt(p->arena, ST_DECL, t->loc);
        s->u.decl.decls = vec_data(&decls, Decl *);
        s->u.decl.n = vec_len(&decls);
        return s;
    }
    return parse_statement(p);
}

Stmt *parse_block_items(Parser *p, SrcLoc loc)
{
    Vec items;
    vec_init(&items, p->arena, sizeof(Stmt *));
    while (!p_is(p, P_RBRACE) && p_cur(p)->kind != TK_EOF && !p->diag->fatal) {
        unsigned errs_before = p->diag->n_errors;
        size_t pos_before = p->pos;
        Stmt *item = parse_block_item(p);
        if (item)
            vec_push_val(&items, Stmt *, item);
        /* Recover only when the parser made no progress; otherwise the
           statement parser has already reached a synchronisation point. */
        if (p->diag->n_errors > errs_before && p->pos == pos_before)
            p_skip_to(p, P_SEMI, P_RBRACE);
    }
    Stmt *s = ast_stmt(p->arena, ST_COMPOUND, loc);
    s->u.compound.items = vec_data(&items, Stmt *);
    s->u.compound.n = vec_len(&items);
    return s;
}

Stmt *parse_compound_in(Parser *p, Scope *scope)
{
    Scope *outer = p->scope;
    p->scope = scope ? scope : scope_push(p->arena, outer, false);
    SrcLoc loc = p_cur(p)->loc;
    p_expect(p, P_LBRACE);
    Stmt *s = parse_block_items(p, loc);
    p_expect(p, P_RBRACE);
    p->scope = outer;
    return s;
}
