#include "parse/parser.h"

#include <stdarg.h>
#include <string.h>

/* ---- token access ---- */

Token *p_peek(Parser *p, size_t k)
{
    size_t i = p->pos + k;
    if (i >= p->n)
        i = p->n - 1; /* the last token is TK_EOF */
    return &p->toks[i];
}

Token *p_cur(Parser *p)
{
    return p_peek(p, 0);
}

void p_advance(Parser *p)
{
    if (p->pos + 1 < p->n)
        p->pos++;
}

bool p_is(Parser *p, Punct pu)
{
    return token_is(p_cur(p), pu);
}

bool p_is_kw(Parser *p, Keyword kw)
{
    return token_is_kw(p_cur(p), kw);
}

bool p_eat(Parser *p, Punct pu)
{
    if (p_is(p, pu)) {
        p_advance(p);
        return true;
    }
    return false;
}

bool p_eat_kw(Parser *p, Keyword kw)
{
    if (p_is_kw(p, kw)) {
        p_advance(p);
        return true;
    }
    return false;
}

void p_error_at(Parser *p, SrcLoc loc, DiagId id, ...)
{
    if (p->quiet)
        return;
    va_list ap;
    va_start(ap, id);
    diag_vreport(p->diag, id, loc, ap);
    va_end(ap);
}

void p_error(Parser *p, DiagId id, ...)
{
    if (p->quiet)
        return;
    va_list ap;
    va_start(ap, id);
    diag_vreport(p->diag, id, p_cur(p)->loc, ap);
    va_end(ap);
}

bool p_expect_desc(Parser *p, const char *what)
{
    if (p->quiet)
        return false;
    p_error(p, ERR_UNEXPECTED_TOKEN, what, token_desc(p_cur(p), p->arena));
    return false;
}

bool p_expect(Parser *p, Punct pu)
{
    if (p_eat(p, pu))
        return true;
    return p_expect_desc(p, arena_printf(p->arena, "'%s'", punct_str(pu)));
}

/* Skips tokens up to and including the next `a` or `b` at brace depth 0. */
void p_skip_to(Parser *p, Punct a, Punct b)
{
    int depth = 0;
    while (p_cur(p)->kind != TK_EOF) {
        if (p_is(p, P_LBRACE)) {
            depth++;
        } else if (p_is(p, P_RBRACE)) {
            if (depth == 0 && b == P_RBRACE) {
                p_advance(p);
                return;
            }
            depth--;
        } else if (depth == 0 && (p_is(p, a) || p_is(p, b))) {
            p_advance(p);
            return;
        }
        p_advance(p);
    }
}

bool p_is_typedef_name(Parser *p, const Token *t)
{
    if (t->kind != TK_IDENT)
        return false;
    Decl *d = scope_lookup(p->scope, t->text);
    return d && d->kind == DK_TYPEDEF;
}

bool p_starts_declaration(Parser *p)
{
    Token *t = p_cur(p);
    if (t->kind != TK_IDENT)
        return false;
    if (t->id != 0) {
        switch ((Keyword)t->id) {
        case KW_TYPEDEF:
        case KW_EXTERN:
        case KW_STATIC:
        case KW_AUTO:
        case KW_REGISTER:
        case KW_CONST:
        case KW_VOLATILE:
        case KW_RESTRICT:
        case KW_INLINE:
        case KW_VOID:
        case KW_CHAR:
        case KW_SHORT:
        case KW_INT:
        case KW_LONG:
        case KW_FLOAT:
        case KW_DOUBLE:
        case KW_SIGNED:
        case KW_UNSIGNED:
        case KW_BOOL:
        case KW_STRUCT:
        case KW_UNION:
        case KW_ENUM:
            return true;
        default:
            return false;
        }
    }
    return p_is_typedef_name(p, t);
}

static Type *parse_record_spec(Parser *p, bool is_union);
static Type *parse_enum_spec(Parser *p);

/* ---- declaration specifiers ---- */

enum {
    S_VOID = 1 << 0,
    S_CHAR = 1 << 1,
    S_SHORT = 1 << 2,
    S_INT = 1 << 3,
    S_LONG = 1 << 4,
    S_FLOAT = 1 << 5,
    S_DOUBLE = 1 << 6,
    S_SIGNED = 1 << 7,
    S_UNSIGNED = 1 << 8,
    S_BOOL = 1 << 9
};

static Type *resolve_basic(Parser *p, unsigned seen, unsigned n_long, unsigned n_short)
{
    unsigned sgn = seen & (S_SIGNED | S_UNSIGNED);
    bool uns = sgn == S_UNSIGNED;
    bool bad = false;

    if (sgn == (S_SIGNED | S_UNSIGNED))
        bad = true;
    if (seen & S_VOID)
        return bad || seen != S_VOID ? (p_error(p, ERR_BAD_SPECIFIER), ty_basic(TY_VOID))
                                     : ty_basic(TY_VOID);
    if (seen & S_BOOL)
        return bad || seen != S_BOOL ? (p_error(p, ERR_BAD_SPECIFIER), ty_basic(TY_BOOL))
                                     : ty_basic(TY_BOOL);
    if (seen & S_CHAR) {
        if (bad || (seen & ~(unsigned)(S_CHAR | S_SIGNED | S_UNSIGNED)))
            p_error(p, ERR_BAD_SPECIFIER);
        return uns ? ty_basic(TY_UCHAR) : (sgn ? ty_basic(TY_SCHAR) : ty_basic(TY_CHAR));
    }
    if (seen & S_SHORT) {
        if (bad || n_short > 1 || n_long ||
            (seen & ~(unsigned)(S_SHORT | S_INT | S_SIGNED | S_UNSIGNED)))
            p_error(p, ERR_BAD_SPECIFIER);
        return uns ? ty_basic(TY_USHORT) : ty_basic(TY_SHORT);
    }
    if (seen & S_FLOAT) {
        if (bad || seen != S_FLOAT)
            p_error(p, ERR_BAD_SPECIFIER);
        return ty_basic(TY_FLOAT);
    }
    if (seen & S_DOUBLE) {
        if (n_long == 0) {
            if (bad || seen != S_DOUBLE)
                p_error(p, ERR_BAD_SPECIFIER);
            return ty_basic(TY_DOUBLE);
        }
        if (n_long == 1 && seen == (S_DOUBLE | S_LONG))
            return ty_basic(TY_LDOUBLE);
        p_error(p, ERR_BAD_SPECIFIER);
        return ty_basic(TY_DOUBLE);
    }
    if (n_long >= 2) {
        if (bad || n_long > 2 || (seen & ~(unsigned)(S_LONG | S_INT | S_SIGNED | S_UNSIGNED)))
            p_error(p, ERR_BAD_SPECIFIER);
        return uns ? ty_basic(TY_ULLONG) : ty_basic(TY_LLONG);
    }
    if (n_long == 1) {
        if (bad || (seen & ~(unsigned)(S_LONG | S_INT | S_SIGNED | S_UNSIGNED)))
            p_error(p, ERR_BAD_SPECIFIER);
        return uns ? ty_basic(TY_ULONG) : ty_basic(TY_LONG);
    }
    if (bad || (seen & ~(unsigned)(S_INT | S_SIGNED | S_UNSIGNED)))
        p_error(p, ERR_BAD_SPECIFIER);
    return uns ? ty_basic(TY_UINT) : ty_basic(TY_INT);
}

Type *parse_decl_specs(Parser *p, DeclSpec *spec)
{
    memset(spec, 0, sizeof *spec);
    unsigned seen = 0;
    unsigned n_long = 0, n_short = 0;
    Type *type = NULL;
    bool any = false;

    for (;;) {
        Token *t = p_cur(p);
        if (t->kind != TK_IDENT)
            break;
        if (t->id != 0) {
            switch ((Keyword)t->id) {
            case KW_TYPEDEF:
            case KW_EXTERN:
            case KW_STATIC:
            case KW_AUTO:
            case KW_REGISTER:
                if (spec->has_storage)
                    p_error(p, ERR_STORAGE_CLASS);
                spec->has_storage = true;
                switch ((Keyword)t->id) {
                case KW_TYPEDEF:
                    spec->sc = SC_TYPEDEF;
                    break;
                case KW_EXTERN:
                    spec->sc = SC_EXTERN;
                    break;
                case KW_STATIC:
                    spec->sc = SC_STATIC;
                    break;
                case KW_AUTO:
                    spec->sc = SC_AUTO;
                    break;
                default:
                    spec->sc = SC_REGISTER;
                    break;
                }
                p_advance(p);
                break;
            case KW_CONST:
                spec->quals |= Q_CONST;
                p_advance(p);
                break;
            case KW_VOLATILE:
                spec->quals |= Q_VOLATILE;
                p_advance(p);
                break;
            case KW_RESTRICT:
                spec->quals |= Q_RESTRICT;
                p_advance(p);
                break;
            case KW_INLINE:
                spec->is_inline = true;
                p_advance(p);
                break;
            case KW_VOID:
                seen |= S_VOID;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_CHAR:
                seen |= S_CHAR;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_SHORT:
                n_short++;
                seen |= S_SHORT;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_INT:
                seen |= S_INT;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_LONG:
                n_long++;
                seen |= S_LONG;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_FLOAT:
                seen |= S_FLOAT;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_DOUBLE:
                seen |= S_DOUBLE;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_SIGNED:
                seen |= S_SIGNED;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_UNSIGNED:
                seen |= S_UNSIGNED;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_BOOL:
                seen |= S_BOOL;
                spec->has_type = true;
                p_advance(p);
                break;
            case KW_COMPLEX:
            case KW_IMAGINARY:
                p_error(p, ERR_NO_COMPLEX);
                p_advance(p);
                spec->has_type = true;
                break;
            case KW_STRUCT:
                type = parse_record_spec(p, false);
                spec->has_type = true;
                break;
            case KW_UNION:
                type = parse_record_spec(p, true);
                spec->has_type = true;
                break;
            case KW_ENUM:
                type = parse_enum_spec(p);
                spec->has_type = true;
                break;
            default:
                goto done;
            }
            any = true;
            continue;
        }
        if (!spec->has_type && p_is_typedef_name(p, t)) {
            Decl *d = scope_lookup(p->scope, t->text);
            type = d->type;
            spec->has_type = true;
            any = true;
            p_advance(p);
            continue;
        }
        break;
    }

done:
    if (!any)
        return NULL;
    if (type) {
        if (seen)
            p_error(p, ERR_BAD_SPECIFIER);
    } else if (seen) {
        type = resolve_basic(p, seen, n_long, n_short);
    } else {
        p_error(p, ERR_IMPLICIT_INT);
        type = ty_basic(TY_INT);
    }
    if (spec->quals)
        type = ty_qualified(p->arena, type, spec->quals);
    return type;
}

Type *parse_type_name(Parser *p)
{
    DeclSpec spec;
    Type *base = parse_decl_specs(p, &spec);
    if (!base || spec.sc != SC_NONE)
        return NULL;
    const char *name = NULL;
    SrcLoc name_loc = p_cur(p)->loc;
    Type *t = parse_declarator(p, base, &name, &name_loc);
    if (!t || name)
        return NULL; /* a type name has no identifier */
    return t;
}

/* ---- declarators ---- */

/* Marker used while parsing a parenthesised declarator. */
static Type placeholder_type;

static Type *type_replace(Arena *a, Type *t, Type *ph, Type *repl)
{
    if (t == ph)
        return repl;
    if (!t)
        return t;
    switch (t->kind) {
    case TY_PTR: {
        Type *base = type_replace(a, t->base, ph, repl);
        if (base == t->base)
            return t;
        Type *n = ty_pointer(a, base);
        n->quals = t->quals;
        return n;
    }
    case TY_ARRAY:
    case TY_VLA: {
        Type *base = type_replace(a, t->base, ph, repl);
        if (base == t->base)
            return t;
        Type *n = (Type *)arena_alloc(a, sizeof(Type), 8);
        *n = *t;
        n->base = base;
        return n;
    }
    case TY_FUNC: {
        Type *ret = type_replace(a, t->base, ph, repl);
        if (ret == t->base)
            return t;
        Type *n = ty_func(a, ret, t->params, t->fn_flags);
        n->param_decls = t->param_decls;
        return n;
    }
    default:
        return t;
    }
}

typedef struct ArrayInfo {
    unsigned quals;
    bool     is_static;
    bool     star;
    Expr    *len;
} ArrayInfo;

typedef struct FuncInfo {
    Param   *params;
    unsigned flags;
    Vec      param_decls;
} FuncInfo;

static unsigned parse_qualifier_list(Parser *p)
{
    unsigned quals = 0;
    for (;;) {
        if (p_is_kw(p, KW_CONST)) {
            quals |= Q_CONST;
        } else if (p_is_kw(p, KW_VOLATILE)) {
            quals |= Q_VOLATILE;
        } else if (p_is_kw(p, KW_RESTRICT)) {
            quals |= Q_RESTRICT;
        } else {
            break;
        }
        p_advance(p);
    }
    return quals;
}

static void parse_array_suffix(Parser *p, ArrayInfo *ai)
{
    memset(ai, 0, sizeof *ai);
    p_expect(p, P_LBRACKET);
    ai->quals = parse_qualifier_list(p);
    if (p_is_kw(p, KW_STATIC)) {
        ai->is_static = true;
        p_advance(p);
        ai->quals |= parse_qualifier_list(p);
    }
    if (p_is(p, P_STAR) && token_is(p_peek(p, 1), P_RBRACKET)) {
        ai->star = true;
        p_advance(p);
    } else if (!p_is(p, P_RBRACKET)) {
        ai->len = parse_assignment(p);
    }
    p_expect(p, P_RBRACKET);
}

static void parse_func_suffix(Parser *p, FuncInfo *fi)
{
    memset(fi, 0, sizeof *fi);
    vec_init(&fi->param_decls, p->arena, sizeof(Decl *));
    p_expect(p, P_LPAREN);
    if (p_is(p, P_RPAREN)) {
        p_advance(p); /* unprototyped: () */
        return;
    }
    if (p_is_kw(p, KW_VOID) && token_is(p_peek(p, 1), P_RPAREN)) {
        p_advance(p);
        p_advance(p);
        fi->flags = FN_PROTOTYPE;
        return;
    }
    /* An identifier list: only valid in a declaration, not a definition. */
    if (p_cur(p)->kind == TK_IDENT && p_cur(p)->id == 0 &&
        !p_is_typedef_name(p, p_cur(p)) &&
        (token_is(p_peek(p, 1), P_COMMA) || token_is(p_peek(p, 1), P_RPAREN))) {
        while (p_cur(p)->kind == TK_IDENT && p_cur(p)->id == 0) {
            fi->params = ty_param_append(p->arena, fi->params, p_cur(p)->text, NULL,
                                         p_cur(p)->loc);
            p_advance(p);
            if (!p_eat(p, P_COMMA))
                break;
        }
        p_expect(p, P_RPAREN);
        fi->flags = FN_ID_LIST;
        return;
    }

    Scope *proto = scope_push(p->arena, p->scope, true);
    p->scope = proto;
    bool bad = false;
    for (;;) {
        if (p_is(p, P_ELLIPSIS)) {
            p_advance(p);
            if (!fi->params)
                p_error(p, ERR_VARIADIC_ONLY);
            fi->flags |= FN_VARIADIC;
            break;
        }
        DeclSpec spec;
        Type *base = parse_decl_specs(p, &spec);
        if (!base) {
            p_error(p, ERR_IMPLICIT_INT);
            bad = true;
            break;
        }
        if (spec.sc != SC_NONE && spec.sc != SC_REGISTER)
            p_error(p, ERR_PARAM_STORAGE);
        const char *name = NULL;
        SrcLoc name_loc = p_cur(p)->loc;
        Type *ty = parse_declarator(p, base, &name, &name_loc);
        if (!ty) {
            bad = true;
            break;
        }
        if (ty->kind == TY_VOID) {
            p_error_at(p, name_loc, ERR_VOID_PARAM);
            ty = ty_basic(TY_INT);
        }
        /* Parameter adjustment: arrays and functions become pointers. */
        if (ty->kind == TY_ARRAY || ty->kind == TY_VLA) {
            unsigned q = ty->array_quals;
            ty = ty_pointer(p->arena, ty->base);
            if (q)
                ty = ty_qualified(p->arena, ty, q);
        } else if (ty->kind == TY_FUNC) {
            ty = ty_pointer(p->arena, ty);
        }
        fi->params = ty_param_append(p->arena, fi->params, name, ty, name_loc);
        if (name) {
            Decl *d = ast_decl(p->arena, DK_PARAM, name, ty, name_loc);
            d->is_param = true;
            d->sc = spec.sc;
            if (scope_lookup_local(proto, name))
                p_error_at(p, name_loc, ERR_DUP_PARAM, name);
            else
                scope_declare(proto, d);
            vec_push_val(&fi->param_decls, Decl *, d);
        }
        if (!p_eat(p, P_COMMA))
            break;
    }
    p->scope = proto->parent;
    if (!bad)
        p_expect(p, P_RPAREN);
    fi->flags |= FN_PROTOTYPE;
}

static Type *make_array_type(Parser *p, Type *elem, const ArrayInfo *ai)
{
    if (ty_is_func(elem)) {
        p_error(p, ERR_ARRAY_OF_FUNC);
        return ty_array(p->arena, ty_basic(TY_INT), 0);
    }
    Type *t;
    if (ai->star) {
        t = ty_vla(p->arena, elem, NULL);
    } else {
        t = ty_array(p->arena, elem, 0);
        t->array_len_expr = ai->len;
    }
    t->array_quals = ai->quals;
    t->array_static = ai->is_static;
    return t;
}

static Type *make_func_type(Parser *p, Type *ret, const FuncInfo *fi)
{
    if (ty_is_array(ret)) {
        p_error(p, ERR_FUNC_RETURNS_ARRAY);
        ret = ty_basic(TY_INT);
    } else if (ty_is_func(ret)) {
        p_error(p, ERR_FUNC_RETURNS_FUNC);
        ret = ty_basic(TY_INT);
    }
    Type *t = ty_func(p->arena, ret, fi->params, fi->flags);
    t->param_decls = fi->param_decls;
    return t;
}

/* Suffixes are applied to the base type from right to left, so the leftmost
   suffix ends up outermost. */
static Type *parse_declarator_suffixes(Parser *p, Type *base)
{
    if (p_is(p, P_LBRACKET)) {
        ArrayInfo ai;
        parse_array_suffix(p, &ai);
        Type *elem = parse_declarator_suffixes(p, base);
        if (!elem)
            return NULL;
        return make_array_type(p, elem, &ai);
    }
    if (p_is(p, P_LPAREN)) {
        FuncInfo fi;
        parse_func_suffix(p, &fi);
        Type *ret = parse_declarator_suffixes(p, base);
        if (!ret)
            return NULL;
        return make_func_type(p, ret, &fi);
    }
    return base;
}

/* True when a '(' starts a parenthesised declarator rather than a parameter
   list. */
static bool p_starts_nested_declarator(Parser *p)
{
    Token *t = p_peek(p, 1);
    if (token_is(t, P_RPAREN))
        return false; /* () */
    if (token_is(t, P_STAR) || token_is(t, P_LPAREN))
        return true;
    if (t->kind == TK_IDENT && t->id == 0)
        return !p_is_typedef_name(p, t);
    return false;
}

Type *parse_declarator(Parser *p, Type *base, const char **name, SrcLoc *name_loc)
{
    while (p_is(p, P_STAR)) {
        p_advance(p);
        unsigned quals = parse_qualifier_list(p);
        base = ty_pointer(p->arena, base);
        if (quals)
            base = ty_qualified(p->arena, base, quals);
    }
    if (p_is(p, P_LPAREN) && p_starts_nested_declarator(p)) {
        p_advance(p);
        const char *inner_name = NULL;
        SrcLoc inner_loc = p_cur(p)->loc;
        Type *inner = parse_declarator(p, &placeholder_type, &inner_name, &inner_loc);
        if (!inner)
            return NULL;
        if (!p_expect(p, P_RPAREN))
            return NULL;
        Type *outer = parse_declarator_suffixes(p, base);
        if (!outer)
            return NULL;
        *name = inner_name;
        *name_loc = inner_loc;
        return type_replace(p->arena, inner, &placeholder_type, outer);
    }
    if (p_cur(p)->kind == TK_IDENT && p_cur(p)->id == 0) {
        *name = p_cur(p)->text;
        *name_loc = p_cur(p)->loc;
        p_advance(p);
    }
    return parse_declarator_suffixes(p, base);
}

/* ---- struct, union and enum specifiers ---- */

static void parse_record_body(Parser *p, Type *type)
{
    Record *rec = type->rec;
    Field *tail = NULL;
    p_expect(p, P_LBRACE);
    if (p_is(p, P_RBRACE)) {
        p_error(p, ERR_EMPTY_STRUCT);
        p_advance(p);
        rec->complete = true;
        return;
    }
    while (!p_is(p, P_RBRACE) && p_cur(p)->kind != TK_EOF && !p->diag->fatal) {
        DeclSpec spec;
        Type *base = parse_decl_specs(p, &spec);
        if (!base) {
            p_error(p, ERR_IMPLICIT_INT);
            p_skip_to(p, P_SEMI, P_RBRACE);
            continue;
        }
        if (spec.sc != SC_NONE)
            p_error(p, ERR_MEMBER_STORAGE);
        if (p_eat(p, P_SEMI)) {
            p_error(p, ERR_NO_DECL); /* anonymous members are C11 */
            continue;
        }
        for (;;) {
            const char *name = NULL;
            SrcLoc name_loc = p_cur(p)->loc;
            Expr *width = NULL;
            bool is_bitfield = false;
            Type *fty;
            if (p_is(p, P_COLON)) {
                fty = base;
                is_bitfield = true;
                p_advance(p);
                width = parse_cond(p);
            } else {
                fty = parse_declarator(p, base, &name, &name_loc);
                if (!fty)
                    break;
                if (p_is(p, P_COLON)) {
                    is_bitfield = true;
                    p_advance(p);
                    width = parse_cond(p);
                }
            }
            if (name && ty_field_find(rec, name))
                p_error_at(p, name_loc, ERR_DUP_MEMBER, name);
            if (ty_is_func(fty))
                p_error_at(p, name_loc, ERR_FIELD_FUNCTION, name ? name : "<anonymous>");
            if (ty_is_variably_modified(fty))
                p_error_at(p, name_loc, ERR_FIELD_VLA, name ? name : "<anonymous>");
            if (fty->kind == TY_ARRAY && fty->len == 0 && !fty->array_len_expr && !is_bitfield) {
                if (type->kind != TY_STRUCT)
                    p_error_at(p, name_loc, ERR_FLEXIBLE_ONLY);
                else if (tail && tail->is_flexible)
                    p_error_at(p, name_loc, ERR_FLEXIBLE_NOT_LAST);
            }
            Field *f = (Field *)arena_alloc(p->arena, sizeof(Field), 8);
            f->name = name;
            f->type = fty;
            f->loc = name_loc;
            f->bit_width_expr = width;
            f->is_bitfield = is_bitfield;
            f->is_flexible = fty->kind == TY_ARRAY && fty->len == 0 &&
                             !fty->array_len_expr && !is_bitfield;
            (void)is_bitfield;
            if (tail)
                tail->next = f;
            else
                rec->fields = f;
            tail = f;
            if (!p_eat(p, P_COMMA))
                break;
        }
        p_expect(p, P_SEMI);
    }
    p_expect(p, P_RBRACE);
    rec->complete = true;
}

static Type *parse_record_spec(Parser *p, bool is_union)
{
    SrcLoc kw_loc = p_cur(p)->loc;
    p_advance(p);
    const char *tag = NULL;
    if (p_cur(p)->kind == TK_IDENT) {
        tag = p_cur(p)->text;
        p_advance(p);
    }
    TypeKind kind = is_union ? TY_UNION : TY_STRUCT;

    if (!p_is(p, P_LBRACE)) {
        if (!tag) {
            p_expect_desc(p, "'{' or a tag name");
            Record *rec = (Record *)arena_alloc(p->arena, sizeof(Record), 8);
            rec->is_union = is_union;
            rec->loc = kw_loc;
            return ty_record(p->arena, kind, rec);
        }
        Type *t = scope_lookup_tag(p->scope, tag);
        if (t) {
            if (t->kind != kind)
                p_error_at(p, kw_loc, ERR_REDECL, tag);
            return t;
        }
        Record *rec = (Record *)arena_alloc(p->arena, sizeof(Record), 8);
        rec->tag = tag;
        rec->is_union = is_union;
        rec->loc = kw_loc;
        t = ty_record(p->arena, kind, rec);
        scope_declare_tag(p->scope, tag, t);
        return t;
    }

    Type *type = NULL;
    if (tag) {
        Type *prev = scope_lookup_tag_local(p->scope, tag);
        if (prev) {
            if (prev->kind != kind) {
                p_error_at(p, kw_loc, ERR_REDECL, tag);
            } else if (prev->rec->complete) {
                p_error_at(p, kw_loc, ERR_DUP_DECL, tag);
                type = prev;
            } else {
                type = prev; /* complete the earlier declaration */
            }
        }
    }
    if (!type) {
        Record *rec = (Record *)arena_alloc(p->arena, sizeof(Record), 8);
        rec->tag = tag;
        rec->is_union = is_union;
        rec->loc = kw_loc;
        type = ty_record(p->arena, kind, rec);
        if (tag)
            scope_declare_tag(p->scope, tag, type);
    }
    parse_record_body(p, type);
    vec_push_val(&p->tu->tags, Type *, type);
    return type;
}

static Type *parse_enum_spec(Parser *p)
{
    SrcLoc kw_loc = p_cur(p)->loc;
    p_advance(p);
    const char *tag = NULL;
    if (p_cur(p)->kind == TK_IDENT) {
        tag = p_cur(p)->text;
        p_advance(p);
    }

    if (!p_is(p, P_LBRACE)) {
        Type *t = tag ? scope_lookup_tag(p->scope, tag) : NULL;
        if (!t || t->kind != TY_ENUM || !t->en->complete) {
            p_error_at(p, kw_loc, ERR_ENUM_TAG, tag ? tag : "<anonymous>");
            Enum *en = (Enum *)arena_alloc(p->arena, sizeof(Enum), 8);
            en->tag = tag;
            en->loc = kw_loc;
            en->complete = true;
            return ty_enum(p->arena, en);
        }
        return t;
    }

    Enum *en = NULL;
    Type *type = NULL;
    if (tag) {
        Type *prev = scope_lookup_tag_local(p->scope, tag);
        if (prev) {
            if (prev->kind != TY_ENUM || prev->en->complete) {
                p_error_at(p, kw_loc, ERR_DUP_DECL, tag);
            } else {
                en = prev->en;
                type = prev;
            }
        }
    }
    if (!en) {
        en = (Enum *)arena_alloc(p->arena, sizeof(Enum), 8);
        en->tag = tag;
        en->loc = kw_loc;
        type = ty_enum(p->arena, en);
        if (tag)
            scope_declare_tag(p->scope, tag, type);
    }

    p_expect(p, P_LBRACE);
    EnumConst *tail = NULL;
    while (!p_is(p, P_RBRACE) && p_cur(p)->kind != TK_EOF) {
        if (p_cur(p)->kind != TK_IDENT) {
            p_expect_desc(p, "an enumerator name");
            break;
        }
        const char *name = p_cur(p)->text;
        SrcLoc loc = p_cur(p)->loc;
        p_advance(p);
        Expr *value = NULL;
        if (p_eat(p, P_ASSIGN))
            value = parse_cond(p);
        Decl *d = ast_decl(p->arena, DK_ENUM_CONST, name, type, loc);
        if (value)
            d->init = ast_init_expr(p->arena, value, loc);
        p_declare(p, d);
        EnumConst *ec = (EnumConst *)arena_alloc(p->arena, sizeof(EnumConst), 8);
        ec->name = name;
        ec->loc = loc;
        ec->decl = d;
        if (tail)
            tail->next = ec;
        else
            en->consts = ec;
        tail = ec;
        if (!p_eat(p, P_COMMA))
            break;
    }
    p_expect(p, P_RBRACE);
    en->complete = true;
    vec_push_val(&p->tu->tags, Type *, type);
    return type;
}

/* ---- declarations ---- */

Decl *p_declare(Parser *p, Decl *d)
{
    Scope *s = p->scope;
    if (!s->is_proto) {
        Decl *old = scope_lookup_local(s, d->name);
        if (old) {
            if (old->kind == DK_TYPEDEF || d->kind == DK_TYPEDEF ||
                old->kind == DK_ENUM_CONST || d->kind == DK_ENUM_CONST ||
                old->kind == DK_PARAM || d->kind == DK_PARAM) {
                p_error_at(p, d->loc, ERR_DUP_DECL, d->name);
                return old;
            }
            if (!ty_compatible(old->type, d->type)) {
                p_error_at(p, d->loc, ERR_REDECL, d->name);
                p_error_at(p, old->loc, NOTE_PREVIOUS_DECL);
                return old;
            }
            /* Compatible redeclaration: merge into the first one. */
            old->type = ty_composite(p->arena, old->type, d->type);
            if (d->sc == SC_STATIC && old->sc == SC_NONE)
                old->sc = SC_STATIC;
            old->all_inline = old->all_inline && d->all_inline;
            old->saw_extern = old->saw_extern || d->saw_extern;
            old->saw_non_inline = old->saw_non_inline || d->saw_non_inline;
            if (d->init) {
                if (old->init) {
                    p_error_at(p, d->loc, ERR_DUP_DECL, d->name);
                } else {
                    old->init = d->init;
                    old->is_definition = true;
                    old->is_tentative = false;
                }
            }
            if (d->body) {
                if (old->body) {
                    p_error_at(p, d->loc, ERR_DUP_DECL, d->name);
                } else {
                    old->body = d->body;
                    old->has_body = true;
                    old->is_definition = true;
                    old->params = d->params;
                }
            }
            return old;
        }
    }
    scope_declare(s, d);
    return d;
}

static Decl *parse_function_definition(Parser *p, const char *name, SrcLoc name_loc,
                                       Type *type, const DeclSpec *spec, Vec *decls)
{
    if (!(type->fn_flags & FN_PROTOTYPE)) {
        p_error_at(p, name_loc, ERR_OLD_STYLE_DEF);
        return NULL;
    }
    for (Param *pm = type->params; pm; pm = pm->next)
        if (!pm->name)
            p_error_at(p, pm->loc, ERR_UNNAMED_PARAM);

    Decl *d = ast_decl(p->arena, DK_FUNC, name, type, name_loc);
    d->sc = spec->sc;
    d->is_inline = spec->is_inline;
    d->has_body = true;
    d->is_definition = true;
    d->all_inline = spec->is_inline && spec->sc != SC_EXTERN;
    d->saw_extern = spec->sc == SC_EXTERN;
    d->saw_non_inline = !spec->is_inline;

    /* Declare the function before its body so that it can call itself. */
    Decl *res = p_declare(p, d);
    bool merged = res != d;
    bool already_defined = merged && res->has_body;
    if (merged) {
        res->has_body = true;
        res->is_definition = true;
        d = res;
    }

    Scope *outer = p->scope;
    Scope *body = scope_push(p->arena, outer, false);
    p->scope = body;
    vec_clear(&d->params);
    for (size_t i = 0; i < vec_len(&type->param_decls); i++) {
        Decl *pd = vec_get(&type->param_decls, Decl *, i);
        if (scope_lookup_local(body, pd->name))
            p_error_at(p, pd->loc, ERR_DUP_PARAM, pd->name);
        else
            scope_declare(body, pd);
        vec_push_val(&d->params, Decl *, pd);
    }
    /* __func__ is declared implicitly in every function body. */
    size_t nlen = strlen(name) + 1;
    Type *fn_type = ty_array(p->arena, ty_qualified(p->arena, ty_basic(TY_CHAR), Q_CONST),
                             nlen);
    Decl *fn = ast_decl(p->arena, DK_VAR, intern_cstr(p->intern, "__func__"), fn_type,
                        name_loc);
    fn->sc = SC_STATIC;
    fn->is_definition = true;
    fn->is_builtin = true;
    fn->init = ast_init_string(p->arena, name, (uint32_t)nlen, false, name_loc);
    scope_declare(body, fn);

    p->func_name = name;
    p->in_function = true;
    p->loop_depth = 0;
    p->switch_depth = 0;
    p->cur_switch = NULL;
    vec_clear(&p->labels);
    vec_clear(&p->gotos);

    SrcLoc brace_loc = p_cur(p)->loc;
    if (p_expect(p, P_LBRACE)) {
        d->body = parse_block_items(p, brace_loc);
        p_expect(p, P_RBRACE);
    }
    for (size_t i = 0; i < vec_len(&p->gotos); i++) {
        const char *g = vec_get(&p->gotos, const char *, i);
        bool found = false;
        for (size_t k = 0; k < vec_len(&p->labels); k++)
            if (vec_get(&p->labels, const char *, k) == g)
                found = true;
        if (!found)
            p_error_at(p, name_loc, ERR_UNDEFINED_LABEL, g);
    }
    p->in_function = false;
    p->func_name = NULL;
    p->scope = outer;

    /* A second definition of the same function is an error. */
    if (already_defined)
        p_error_at(p, name_loc, ERR_DUP_DECL, name);

    if (decls)
        vec_push_val(decls, Decl *, d);
    return d;
}

Decl *parse_declaration(Parser *p, bool file_scope, bool *is_func_def, Vec *decls)
{
    if (is_func_def)
        *is_func_def = false;
    DeclSpec spec;
    Type *base = parse_decl_specs(p, &spec);
    if (!base) {
        p_error(p, ERR_IMPLICIT_INT);
        return NULL;
    }
    if (p_is(p, P_SEMI)) {
        SrcLoc semi_loc = p_cur(p)->loc;
        p_advance(p);
        if (base->kind == TY_STRUCT || base->kind == TY_UNION || base->kind == TY_ENUM) {
            /* Only the tag was declared. A synthetic declaration keeps the
               definition in the declaration list so that sema lays it out
               at the right point in the translation unit. */
            Decl *d = ast_decl(p->arena, DK_BUILTIN_TYPE, NULL, base, semi_loc);
            d->is_builtin = true;
            vec_push_val(&p->scope->decls, Decl *, d);
            if (decls)
                vec_push_val(decls, Decl *, d);
            return NULL;
        }
        p_error(p, ERR_NO_DECL);
        return NULL;
    }

    const char *name = NULL;
    SrcLoc name_loc = p_cur(p)->loc;
    Type *type = parse_declarator(p, base, &name, &name_loc);
    if (!type)
        return NULL;
    if (!name) {
        p_error(p, ERR_NO_DECL);
        p_skip_to(p, P_SEMI, P_SEMI);
        return NULL;
    }

    if (spec.sc == SC_TYPEDEF) {
        if (p_is(p, P_ASSIGN)) {
            p_error(p, ERR_TYPEDEF_INIT);
            p_skip_to(p, P_SEMI, P_SEMI);
        }
        p_expect(p, P_SEMI);
        Decl *d = ast_decl(p->arena, DK_TYPEDEF, name, type, name_loc);
        d->sc = SC_TYPEDEF;
        Decl *res = p_declare(p, d);
        if (decls)
            vec_push_val(decls, Decl *, res);
        return res;
    }

    if (ty_is_func(type)) {
        bool looks_like_def = p_is(p, P_LBRACE);
        bool old_style = !looks_like_def && !p_is(p, P_SEMI) && !p_is(p, P_COMMA) &&
                         !p_is(p, P_ASSIGN) && p_starts_declaration(p);
        if (looks_like_def || old_style) {
            if (old_style) {
                p_error(p, ERR_OLD_STYLE_DEF);
                p_skip_to(p, P_LBRACE, P_SEMI);
            }
            if (is_func_def)
                *is_func_def = true;
            return parse_function_definition(p, name, name_loc, type, &spec, decls);
        }
    }

    Decl *first = NULL;
    for (;;) {
        Decl *d = ast_decl(p->arena, ty_is_func(type) ? DK_FUNC : DK_VAR, name, type,
                           name_loc);
        d->sc = spec.sc;
        d->is_inline = spec.is_inline;
        d->all_inline = spec.is_inline && spec.sc != SC_EXTERN;
        d->saw_extern = spec.sc == SC_EXTERN;
        d->saw_non_inline = !spec.is_inline;
        if (file_scope && !ty_is_func(type) && spec.sc != SC_EXTERN && !p_is(p, P_ASSIGN))
            d->is_tentative = true;
        /* The scope of an identifier begins just after its declarator, so the
           declaration is visible inside its own initializer. */
        Decl *res = p_declare(p, d);
        if (p_eat(p, P_ASSIGN)) {
            Init *init = parse_initializer(p);
            if (res->init)
                p_error_at(p, name_loc, ERR_DUP_DECL, name);
            else {
                res->init = init;
                res->is_definition = true;
                res->is_tentative = false;
            }
        }
        if (decls)
            vec_push_val(decls, Decl *, res);
        if (!first)
            first = res;
        if (p_eat(p, P_COMMA)) {
            name = NULL;
            name_loc = p_cur(p)->loc;
            type = parse_declarator(p, base, &name, &name_loc);
            if (!type)
                return first;
            if (!name) {
                p_error(p, ERR_NO_DECL);
                p_skip_to(p, P_SEMI, P_SEMI);
                return first;
            }
            continue;
        }
        p_expect(p, P_SEMI);
        break;
    }
    return first;
}

/* ---- translation unit ---- */

static void p_builtin_decls(Parser *p)
{
    Arena *a = p->arena;
    Record *rec = (Record *)arena_alloc(a, sizeof(Record), 8);
    rec->tag = intern_cstr(p->intern, "__va_list_tag");
    rec->is_union = false;
    rec->complete = true;
    rec->loc = SRC_LOC_NONE;

    static const char *const names[] = { "gp_offset", "fp_offset", "overflow_arg_area",
                                         "reg_save_area" };
    static const TypeKind kinds[] = { TY_UINT, TY_UINT, TY_PTR, TY_PTR };
    Field *tail = NULL;
    for (size_t i = 0; i < 4; i++) {
        Field *f = (Field *)arena_alloc(a, sizeof(Field), 8);
        f->name = intern_cstr(p->intern, names[i]);
        f->type = kinds[i] == TY_PTR ? ty_pointer(a, ty_basic(TY_VOID))
                                     : ty_basic(kinds[i]);
        f->loc = SRC_LOC_NONE;
        if (tail)
            tail->next = f;
        else
            rec->fields = f;
        tail = f;
    }
    ty_layout_record(rec, a);

    Type *tag_type = ty_record(a, TY_STRUCT, rec);
    Type *va_list = ty_array(a, tag_type, 1);
    Decl *d = ast_decl(a, DK_TYPEDEF, intern_cstr(p->intern, "__builtin_va_list"),
                       va_list, SRC_LOC_NONE);
    d->is_builtin = true;
    scope_declare(p->scope, d);
}

Parser *parser_create(CompilerContext *ctx, Token *toks, size_t n)
{
    Parser *p = (Parser *)arena_alloc(ctx->arena, sizeof(Parser), 8);
    p->ctx = ctx;
    p->arena = ctx->arena;
    p->intern = &ctx->intern;
    p->diag = &ctx->diag;
    p->toks = toks;
    p->n = n;
    p->pos = 0;
    p->loop_depth = 0;
    p->switch_depth = 0;
    p->cur_switch = NULL;
    vec_init(&p->labels, ctx->arena, sizeof(const char *));
    vec_init(&p->gotos, ctx->arena, sizeof(const char *));
    p->func_name = NULL;
    p->in_function = false;
    p->quiet = false;

    p->tu = (TranslationUnit *)arena_alloc(ctx->arena, sizeof(TranslationUnit), 8);
    vec_init(&p->tu->tags, ctx->arena, sizeof(Type *));
    vec_init(&p->tu->strings, ctx->arena, sizeof(Expr *));
    p->scope = scope_push(ctx->arena, NULL, false);
    p->tu->file_scope = p->scope;
    p_builtin_decls(p);
    return p;
}

TranslationUnit *parse_translation_unit(Parser *p)
{
    while (p_cur(p)->kind != TK_EOF && !p->diag->fatal) {
        if (p_eat(p, P_SEMI))
            continue;
        unsigned errs_before = p->diag->n_errors;
        size_t pos_before = p->pos;
        Vec decls;
        vec_init(&decls, p->arena, sizeof(Decl *));
        bool is_def = false;
        parse_declaration(p, true, &is_def, &decls);
        if (p->diag->n_errors > errs_before && p->pos == pos_before)
            p_skip_to(p, P_SEMI, P_RBRACE);
    }
    return p->tu;
}
