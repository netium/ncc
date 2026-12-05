#include "ast/ast_print.h"

#include <string.h>

#include "parse/scope.h"

static void indent(StrBuf *sb, int depth)
{
    for (int i = 0; i < depth; i++)
        sb_puts(sb, "  ");
}

static const char *sc_str(StorageClass sc)
{
    switch (sc) {
    case SC_TYPEDEF:
        return "typedef";
    case SC_EXTERN:
        return "extern";
    case SC_STATIC:
        return "static";
    case SC_AUTO:
        return "auto";
    case SC_REGISTER:
        return "register";
    default:
        return "none";
    }
}

static const char *implicit_str(ImplicitKind ik)
{
    switch (ik) {
    case IC_INT_PROM:
        return "int-promote";
    case IC_USUAL_ARITH:
        return "usual-arith";
    case IC_ARRAY_DECAY:
        return "array-decay";
    case IC_FUNC_DECAY:
        return "func-decay";
    case IC_LVALUE:
        return "lvalue";
    case IC_TO_BOOL:
        return "to-bool";
    case IC_PTR_CONV:
        return "ptr-conv";
    case IC_ASSIGN:
        return "assign";
    case IC_DEFAULT_ARG:
        return "default-arg";
    case IC_INT_TO_PTR:
        return "int-to-ptr";
    case IC_PTR_TO_INT:
        return "ptr-to-int";
    case IC_BITFIELD:
        return "bitfield";
    }
    return "?";
}

static const char *builtin_str(BuiltinKind k)
{
    switch (k) {
    case BUILTIN_VA_START:
        return "va_start";
    case BUILTIN_VA_ARG:
        return "va_arg";
    case BUILTIN_VA_END:
        return "va_end";
    case BUILTIN_VA_COPY:
        return "va_copy";
    case BUILTIN_INFF:
        return "inff";
    case BUILTIN_NANF:
        return "nanf";
    case BUILTIN_HUGE_VAL:
        return "huge_val";
    }
    return "?";
}

static void print_const(StrBuf *sb, const ConstVal *cv)
{
    switch (cv->kind) {
    case CV_INT:
        if (cv->v.i.is_unsigned)
            sb_printf(sb, " const=%llu", (unsigned long long)cv->v.i.bits);
        else
            sb_printf(sb, " const=%lld", (long long)cv->v.i.bits);
        break;
    case CV_FLOAT:
        sb_printf(sb, " const=%g", cv->v.f);
        break;
    case CV_ADDR:
        if (cv->v.addr.sym)
            sb_printf(sb, " const=&%s%+lld", cv->v.addr.sym, (long long)cv->v.addr.off);
        else
            sb_printf(sb, " const=%lld", (long long)cv->v.addr.off);
        break;
    case CV_NONE:
        break;
    }
}

static void print_attrs(StrBuf *sb, const Expr *e, Arena *arena)
{
    if (e->type)
        sb_printf(sb, " type=%s", ty_str(e->type, arena));
    if (e->is_lvalue)
        sb_puts(sb, " lvalue");
    print_const(sb, &e->cv);
}

static void print_init(StrBuf *sb, const Init *init, int depth, Arena *arena);

static void print_designator(StrBuf *sb, const Designator *d)
{
    for (; d; d = d->next) {
        if (d->kind == DESG_INDEX)
            sb_printf(sb, "[%lld]", (long long)(d->index_expr && d->index_expr->cv.kind == CV_INT
                                                    ? (long long)d->index_expr->cv.v.i.bits
                                                    : -1));
        else
            sb_printf(sb, ".%s", d->field);
    }
}

static void print_init(StrBuf *sb, const Init *init, int depth, Arena *arena)
{
    if (!init)
        return;
    indent(sb, depth);
    switch (init->kind) {
    case IK_EXPR:
        sb_puts(sb, "InitExpr\n");
        ast_print_expr(sb, init->u.expr, depth + 1, arena);
        break;
    case IK_STRING:
        sb_printf(sb, "InitString len=%u%s\n", init->u.str.len,
                  init->u.str.wide ? " wide" : "");
        break;
    case IK_LIST:
        sb_puts(sb, "InitList\n");
        for (size_t i = 0; i < init->u.list.n; i++) {
            const InitItem *item = &init->u.list.items[i];
            indent(sb, depth + 1);
            sb_puts(sb, "Item");
            if (item->desig) {
                sb_putc(sb, ' ');
                print_designator(sb, item->desig);
            }
            sb_putc(sb, '\n');
            print_init(sb, item->init, depth + 2, arena);
        }
        break;
    }
}

void ast_print_expr(StrBuf *sb, const Expr *e, int depth, Arena *arena)
{
    if (!e) {
        indent(sb, depth);
        sb_puts(sb, "(null)\n");
        return;
    }
    indent(sb, depth);
    switch (e->kind) {
    case EX_IDENT:
        sb_printf(sb, "Ident %s", e->u.ident.decl ? e->u.ident.decl->name : "?");
        break;
    case EX_INT:
        if (e->type && !ty_is_signed(e->type))
            sb_printf(sb, "IntLit %llu", (unsigned long long)e->u.num.bits);
        else
            sb_printf(sb, "IntLit %lld", (long long)e->u.num.bits);
        break;
    case EX_FLOAT:
        sb_printf(sb, "FloatLit %g", e->cv.kind == CV_FLOAT ? e->cv.v.f : 0.0);
        break;
    case EX_CHAR:
        sb_printf(sb, "CharLit %lld", (long long)e->u.chr.value);
        break;
    case EX_STRING:
        sb_printf(sb, "StringLit len=%u%s", e->u.str.len, e->u.str.wide ? " wide" : "");
        break;
    case EX_PAREN:
        sb_puts(sb, "Paren");
        break;
    case EX_CALL:
        sb_puts(sb, "Call");
        break;
    case EX_BINARY:
        sb_printf(sb, "Binary %s", ast_binop_str(e->u.bin.op));
        break;
    case EX_UNARY:
        sb_printf(sb, "Unary %s", ast_unop_str(e->u.un.op));
        break;
    case EX_POSTFIX:
        sb_printf(sb, "Postfix %s%s", e->u.postfix.is_prefix ? "prefix " : "",
                  e->u.postfix.is_inc ? "++" : "--");
        break;
    case EX_ASSIGN:
        sb_printf(sb, "Assign %s", ast_assignop_str(e->u.assign.op));
        break;
    case EX_COND:
        sb_puts(sb, "Cond");
        break;
    case EX_CAST:
        sb_puts(sb, "Cast");
        break;
    case EX_IMPLICIT:
        sb_printf(sb, "Implicit %s", implicit_str(e->u.imp.ik));
        break;
    case EX_MEMBER:
        sb_printf(sb, "Member %s%s", e->u.member.name,
                  e->u.member.is_arrow ? " arrow" : "");
        break;
    case EX_SUBSCRIPT:
        sb_puts(sb, "Subscript");
        break;
    case EX_SIZEOF:
        sb_puts(sb, "Sizeof");
        break;
    case EX_COMPOUND_LIT:
        sb_puts(sb, "CompoundLit");
        break;
    case EX_ADDR:
        sb_puts(sb, "AddrOf");
        break;
    case EX_DEREF:
        sb_puts(sb, "Deref");
        break;
    case EX_COMMA:
        sb_puts(sb, "Comma");
        break;
    case EX_BUILTIN:
        sb_printf(sb, "Builtin %s", builtin_str(e->u.builtin.kind));
        break;
    case EX_POISON:
        sb_puts(sb, "Poison");
        break;
    }
    print_attrs(sb, e, arena);
    sb_putc(sb, '\n');

    switch (e->kind) {
    case EX_PAREN:
        ast_print_expr(sb, e->u.paren.inner, depth + 1, arena);
        break;
    case EX_CALL:
        ast_print_expr(sb, e->u.call.callee, depth + 1, arena);
        for (size_t i = 0; i < e->u.call.nargs; i++)
            ast_print_expr(sb, e->u.call.args[i], depth + 1, arena);
        break;
    case EX_BINARY:
        ast_print_expr(sb, e->u.bin.lhs, depth + 1, arena);
        ast_print_expr(sb, e->u.bin.rhs, depth + 1, arena);
        break;
    case EX_UNARY:
        ast_print_expr(sb, e->u.un.operand, depth + 1, arena);
        break;
    case EX_POSTFIX:
        ast_print_expr(sb, e->u.postfix.operand, depth + 1, arena);
        break;
    case EX_ASSIGN:
        ast_print_expr(sb, e->u.assign.lhs, depth + 1, arena);
        ast_print_expr(sb, e->u.assign.rhs, depth + 1, arena);
        break;
    case EX_COND:
        ast_print_expr(sb, e->u.cond.cond, depth + 1, arena);
        ast_print_expr(sb, e->u.cond.then_, depth + 1, arena);
        ast_print_expr(sb, e->u.cond.else_, depth + 1, arena);
        break;
    case EX_CAST:
        indent(sb, depth + 1);
        sb_printf(sb, "TargetType %s\n", ty_str(e->u.cast.ty, arena));
        ast_print_expr(sb, e->u.cast.operand, depth + 1, arena);
        break;
    case EX_IMPLICIT:
        ast_print_expr(sb, e->u.imp.operand, depth + 1, arena);
        break;
    case EX_MEMBER:
        ast_print_expr(sb, e->u.member.base, depth + 1, arena);
        break;
    case EX_SUBSCRIPT:
        ast_print_expr(sb, e->u.sub.base, depth + 1, arena);
        ast_print_expr(sb, e->u.sub.index, depth + 1, arena);
        break;
    case EX_SIZEOF:
        if (e->u.szof.ty) {
            indent(sb, depth + 1);
            sb_printf(sb, "OperandType %s\n", ty_str(e->u.szof.ty, arena));
        }
        if (e->u.szof.operand)
            ast_print_expr(sb, e->u.szof.operand, depth + 1, arena);
        break;
    case EX_COMPOUND_LIT:
        indent(sb, depth + 1);
        sb_printf(sb, "LiteralType %s\n", ty_str(e->u.clit.ty, arena));
        print_init(sb, e->u.clit.init, depth + 1, arena);
        break;
    case EX_ADDR:
    case EX_DEREF:
        ast_print_expr(sb, e->u.addr.operand, depth + 1, arena);
        break;
    case EX_COMMA:
        ast_print_expr(sb, e->u.comma.lhs, depth + 1, arena);
        ast_print_expr(sb, e->u.comma.rhs, depth + 1, arena);
        break;
    case EX_BUILTIN:
        if (e->u.builtin.ap)
            ast_print_expr(sb, e->u.builtin.ap, depth + 1, arena);
        if (e->u.builtin.src)
            ast_print_expr(sb, e->u.builtin.src, depth + 1, arena);
        if (e->u.builtin.arg_type) {
            indent(sb, depth + 1);
            sb_printf(sb, "ArgType %s\n", ty_str(e->u.builtin.arg_type, arena));
        }
        break;
    default:
        break;
    }
}

void ast_print_stmt(StrBuf *sb, const Stmt *st, int depth, Arena *arena)
{
    if (!st) {
        indent(sb, depth);
        sb_puts(sb, "(null)\n");
        return;
    }
    indent(sb, depth);
    switch (st->kind) {
    case ST_COMPOUND:
        sb_puts(sb, "CompoundStmt\n");
        for (size_t i = 0; i < st->u.compound.n; i++)
            ast_print_stmt(sb, st->u.compound.items[i], depth + 1, arena);
        return;
    case ST_EXPR:
        sb_puts(sb, "ExprStmt\n");
        ast_print_expr(sb, st->u.expr.e, depth + 1, arena);
        return;
    case ST_IF:
        sb_puts(sb, "IfStmt\n");
        ast_print_expr(sb, st->u.if_.cond, depth + 1, arena);
        ast_print_stmt(sb, st->u.if_.then_, depth + 1, arena);
        if (st->u.if_.else_)
            ast_print_stmt(sb, st->u.if_.else_, depth + 1, arena);
        return;
    case ST_WHILE:
        sb_puts(sb, "WhileStmt\n");
        ast_print_expr(sb, st->u.loop.cond, depth + 1, arena);
        ast_print_stmt(sb, st->u.loop.body, depth + 1, arena);
        return;
    case ST_DO:
        sb_puts(sb, "DoStmt\n");
        ast_print_stmt(sb, st->u.loop.body, depth + 1, arena);
        ast_print_expr(sb, st->u.loop.cond, depth + 1, arena);
        return;
    case ST_FOR:
        sb_puts(sb, "ForStmt\n");
        if (st->u.for_.init)
            ast_print_stmt(sb, st->u.for_.init, depth + 1, arena);
        if (st->u.for_.cond)
            ast_print_expr(sb, st->u.for_.cond, depth + 1, arena);
        if (st->u.for_.step)
            ast_print_expr(sb, st->u.for_.step, depth + 1, arena);
        ast_print_stmt(sb, st->u.for_.body, depth + 1, arena);
        return;
    case ST_SWITCH:
        sb_puts(sb, "SwitchStmt\n");
        ast_print_expr(sb, st->u.switch_.cond, depth + 1, arena);
        ast_print_stmt(sb, st->u.switch_.body, depth + 1, arena);
        return;
    case ST_CASE:
        sb_printf(sb, "CaseStmt %lld\n", (long long)st->u.case_.value);
        ast_print_stmt(sb, st->u.case_.stmt, depth + 1, arena);
        return;
    case ST_DEFAULT:
        sb_puts(sb, "DefaultStmt\n");
        ast_print_stmt(sb, st->u.default_.stmt, depth + 1, arena);
        return;
    case ST_LABEL:
        sb_printf(sb, "Label %s\n", st->u.label.name);
        ast_print_stmt(sb, st->u.label.stmt, depth + 1, arena);
        return;
    case ST_GOTO:
        sb_printf(sb, "Goto %s\n", st->u.goto_.name);
        return;
    case ST_BREAK:
        sb_puts(sb, "BreakStmt\n");
        return;
    case ST_CONTINUE:
        sb_puts(sb, "ContinueStmt\n");
        return;
    case ST_RETURN:
        sb_puts(sb, "ReturnStmt\n");
        if (st->u.ret.value)
            ast_print_expr(sb, st->u.ret.value, depth + 1, arena);
        return;
    case ST_NULL:
        sb_puts(sb, "NullStmt\n");
        return;
    case ST_DECL:
        sb_puts(sb, "DeclStmt\n");
        for (size_t i = 0; i < st->u.decl.n; i++)
            ast_print_decl(sb, st->u.decl.decls[i], depth + 1, arena);
        return;
    case ST_POISON:
        sb_puts(sb, "Poison\n");
        return;
    }
}

void ast_print_decl(StrBuf *sb, const Decl *d, int depth, Arena *arena)
{
    if (!d)
        return;
    indent(sb, depth);
    switch (d->kind) {
    case DK_VAR:
        sb_printf(sb, "VarDecl %s", d->name ? d->name : "<anonymous>");
        break;
    case DK_FUNC:
        sb_printf(sb, "FuncDecl %s", d->name ? d->name : "<anonymous>");
        break;
    case DK_TYPEDEF:
        sb_printf(sb, "TypedefDecl %s", d->name ? d->name : "<anonymous>");
        break;
    case DK_PARAM:
        sb_printf(sb, "ParamDecl %s", d->name ? d->name : "<anonymous>");
        break;
    case DK_ENUM_CONST:
        sb_printf(sb, "EnumConst %s", d->name ? d->name : "<anonymous>");
        break;
    case DK_BUILTIN_TYPE:
        sb_printf(sb, "BuiltinType %s", d->name ? d->name : "<anonymous>");
        break;
    }
    if (d->type)
        sb_printf(sb, " type=%s", ty_str(d->type, arena));
    sb_printf(sb, " sc=%s", sc_str(d->sc));
    if (d->is_tentative)
        sb_puts(sb, " tentative");
    if (d->is_inline)
        sb_puts(sb, " inline");
    if (d->linkage == LK_INTERNAL)
        sb_puts(sb, " internal");
    else if (d->linkage == LK_EXTERNAL)
        sb_puts(sb, " external");
    sb_putc(sb, '\n');

    if (d->init)
        print_init(sb, d->init, depth + 1, arena);
    if (d->kind == DK_FUNC) {
        for (size_t i = 0; i < vec_len(&d->params); i++)
            ast_print_decl(sb, vec_get(&d->params, Decl *, i), depth + 1, arena);
        if (d->body)
            ast_print_stmt(sb, d->body, depth + 1, arena);
    }
}

static void print_tag(StrBuf *sb, const Type *t, int depth, Arena *arena)
{
    indent(sb, depth);
    if (t->kind == TY_ENUM) {
        sb_printf(sb, "EnumDecl %s\n", t->en->tag ? t->en->tag : "<anonymous>");
        for (EnumConst *ec = t->en->consts; ec; ec = ec->next) {
            indent(sb, depth + 1);
            sb_printf(sb, "Enumerator %s = %lld\n", ec->name, (long long)ec->value);
        }
        return;
    }
    const Record *rec = t->rec;
    sb_printf(sb, "RecordDecl %s %s size=%llu align=%u\n", t->kind == TY_STRUCT ? "struct" : "union",
              rec->tag ? rec->tag : "<anonymous>", (unsigned long long)rec->size, rec->align);
    for (const Field *f = rec->fields; f; f = f->next) {
        indent(sb, depth + 1);
        sb_printf(sb, "Field %s type=%s offset=%llu", f->name ? f->name : "<anonymous>",
                  ty_str(f->type, arena), (unsigned long long)f->offset);
        if (f->is_bitfield)
            sb_printf(sb, " bits=%u+%u", f->bit_off, f->bit_width);
        if (f->is_flexible)
            sb_puts(sb, " flexible");
        sb_putc(sb, '\n');
    }
}

void ast_print(StrBuf *sb, const TranslationUnit *tu, Arena *arena)
{
    sb_puts(sb, "TranslationUnit\n");
    for (size_t i = 0; i < vec_len(&tu->tags); i++)
        print_tag(sb, vec_get(&tu->tags, Type *, i), 1, arena);
    Scope *fs = tu->file_scope;
    for (size_t i = 0; i < vec_len(&fs->decls); i++) {
        Decl *d = vec_get(&fs->decls, Decl *, i);
        if (d->is_builtin)
            continue;
        ast_print_decl(sb, d, 1, arena);
    }
}
