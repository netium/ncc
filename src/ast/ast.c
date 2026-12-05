#include "ast/ast.h"

Expr *ast_expr(Arena *a, ExprKind kind, SrcLoc loc)
{
    Expr *e = (Expr *)arena_alloc(a, sizeof(Expr), 8);
    e->kind = kind;
    e->loc = loc;
    e->cv.kind = CV_NONE;
    return e;
}

Stmt *ast_stmt(Arena *a, StmtKind kind, SrcLoc loc)
{
    Stmt *s = (Stmt *)arena_alloc(a, sizeof(Stmt), 8);
    s->kind = kind;
    s->loc = loc;
    return s;
}

Decl *ast_decl(Arena *a, DeclKind kind, const char *name, Type *type, SrcLoc loc)
{
    Decl *d = (Decl *)arena_alloc(a, sizeof(Decl), 8);
    d->kind = kind;
    d->name = name;
    d->type = type;
    d->loc = loc;
    d->sc = SC_NONE;
    d->linkage = LK_NONE;
    d->ir_slot = -1;
    vec_init(&d->params, a, sizeof(Decl *));
    return d;
}

Init *ast_init_expr(Arena *a, Expr *e, SrcLoc loc)
{
    Init *i = (Init *)arena_alloc(a, sizeof(Init), 8);
    i->kind = IK_EXPR;
    i->loc = loc;
    i->u.expr = e;
    return i;
}

Init *ast_init_list(Arena *a, SrcLoc loc)
{
    Init *i = (Init *)arena_alloc(a, sizeof(Init), 8);
    i->kind = IK_LIST;
    i->loc = loc;
    i->u.list.items = NULL;
    i->u.list.n = 0;
    return i;
}

Init *ast_init_string(Arena *a, const char *data, uint32_t len, bool wide, SrcLoc loc)
{
    Init *i = (Init *)arena_alloc(a, sizeof(Init), 8);
    i->kind = IK_STRING;
    i->loc = loc;
    i->u.str.data = data;
    i->u.str.len = len;
    i->u.str.wide = wide;
    return i;
}

const char *ast_binop_str(BinOp op)
{
    switch (op) {
    case BIN_ADD:
        return "+";
    case BIN_SUB:
        return "-";
    case BIN_MUL:
        return "*";
    case BIN_DIV:
        return "/";
    case BIN_MOD:
        return "%";
    case BIN_SHL:
        return "<<";
    case BIN_SHR:
        return ">>";
    case BIN_LT:
        return "<";
    case BIN_GT:
        return ">";
    case BIN_LE:
        return "<=";
    case BIN_GE:
        return ">=";
    case BIN_EQ:
        return "==";
    case BIN_NE:
        return "!=";
    case BIN_AND:
        return "&";
    case BIN_XOR:
        return "^";
    case BIN_OR:
        return "|";
    case BIN_LAND:
        return "&&";
    case BIN_LOR:
        return "||";
    }
    return "?";
}

const char *ast_unop_str(UnOp op)
{
    switch (op) {
    case UN_PLUS:
        return "+";
    case UN_MINUS:
        return "-";
    case UN_NOT:
        return "!";
    case UN_BITNOT:
        return "~";
    }
    return "?";
}

const char *ast_assignop_str(AssignOp op)
{
    switch (op) {
    case ASG_ASSIGN:
        return "=";
    case ASG_ADD:
        return "+=";
    case ASG_SUB:
        return "-=";
    case ASG_MUL:
        return "*=";
    case ASG_DIV:
        return "/=";
    case ASG_MOD:
        return "%=";
    case ASG_SHL:
        return "<<=";
    case ASG_SHR:
        return ">>=";
    case ASG_AND:
        return "&=";
    case ASG_XOR:
        return "^=";
    case ASG_OR:
        return "|=";
    }
    return "?";
}
