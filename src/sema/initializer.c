/* Initializer flattening: turns an initializer tree into an ordered list of
   writes with byte offsets, applying designators, brace elision and string
   initialization. */

#include "sema/sema.h"

#include <string.h>

typedef struct Iter {
    InitItem *items;
    size_t    n;
    size_t    i;
} Iter;

typedef struct Flat {
    Sema     *s;
    InitPlan *plan;
    bool      is_static;
} Flat;

static bool fill_object(Flat *f, Type *t, uint64_t off, Iter *it, bool braced);
static bool fill_aggregate(Flat *f, Type *t, uint64_t off, Iter *it, bool braced);

static bool is_char_array(Type *t)
{
    return ty_is_array(t) && ty_is_char(t->base);
}

static bool is_wide_array(Type *t)
{
    return ty_is_array(t) && ty_is_integer(t->base) && ty_size(t->base) == 4 &&
           !ty_is_char(t->base);
}

static InitWrite *new_write(Flat *f, uint64_t off, Type *t)
{
    InitWrite *w = (InitWrite *)vec_push(&f->plan->writes);
    memset(w, 0, sizeof *w);
    w->offset = off;
    w->type = t;
    w->size = ty_size(t);
    return w;
}

static bool add_scalar_expr(Flat *f, Type *t, uint64_t off, Expr *e, Field *field)
{
    Sema *s = f->s;
    e = sema_check_expr(s, e);
    e = sema_lvalue_conv(s, sema_decay(s, e));
    e = sema_assign_conv(s, e, t, e->loc);
    InitWrite *w = new_write(f, off, t);
    w->kind = IW_EXPR;
    w->value = e;
    w->field = field;
    w->is_const = const_eval(s, e, &w->cv, true);
    if (f->is_static && !w->is_const) {
        diag_report(s->diag, ERR_INIT_NOT_CONST, e->loc);
        return false;
    }
    return true;
}

static bool add_scalar(Flat *f, Type *t, uint64_t off, Init *init, Field *field)
{
    Sema *s = f->s;
    if (init->kind == IK_LIST) {
        if (init->u.list.n == 0) {
            f->plan->needs_zero = true;
            return true;
        }
        if (init->u.list.n > 1 || init->u.list.items[0].desig) {
            diag_report(s->diag, ERR_TOO_MANY_INIT, init->loc);
            return false;
        }
        init = init->u.list.items[0].init;
    }
    if (init->kind == IK_STRING) {
        /* A string literal initialising a pointer: the address of the literal. */
        Expr *e = ast_expr(s->arena, EX_STRING, init->loc);
        e->u.str.data = init->u.str.data;
        e->u.str.len = init->u.str.len;
        e->u.str.wide = init->u.str.wide;
        e->type = init->u.str.wide
                      ? ty_array(s->arena, ty_basic(TY_INT), init->u.str.len / 4)
                      : ty_array(s->arena, ty_basic(TY_CHAR), init->u.str.len);
        e->is_lvalue = true;
        vec_push_val(&s->tu->strings, Expr *, e);
        return add_scalar_expr(f, t, off, e, field);
    }
    if (init->kind != IK_EXPR) {
        diag_report(s->diag, ERR_INIT_TYPE, init->loc, ty_str(t, s->arena), "a braced list");
        return false;
    }
    return add_scalar_expr(f, t, off, init->u.expr, field);
}

static bool add_string(Flat *f, Type *t, uint64_t off, Init *init)
{
    Sema *s = f->s;
    bool wide = init->u.str.wide;
    if (wide ? !is_wide_array(t) : !is_char_array(t)) {
        diag_report(s->diag, ERR_INIT_TYPE, init->loc, ty_str(t, s->arena),
                    "a string literal");
        return false;
    }
    Type *elem = t->base;
    uint64_t esz = ty_size(elem);
    uint64_t cap = t->kind == TY_ARRAY ? t->len * esz : 0;
    uint64_t n = init->u.str.len;
    if (t->kind == TY_ARRAY && t->len) {
        if (n > cap) {
            /* The terminating null may be dropped, nothing else. */
            if (n - esz > cap) {
                diag_report(s->diag, ERR_TOO_MANY_INIT, init->loc);
                return false;
            }
            n = cap;
        }
    }
    /* Give the literal a label so that the back end can reference it. */
    Expr *lit = ast_expr(s->arena, EX_STRING, init->loc);
    lit->u.str.data = init->u.str.data;
    lit->u.str.len = init->u.str.len;
    lit->u.str.wide = wide;
    lit->type = wide ? ty_array(s->arena, ty_basic(TY_INT), init->u.str.len / 4)
                     : ty_array(s->arena, ty_basic(TY_CHAR), init->u.str.len);
    lit->is_lvalue = true;
    vec_push_val(&s->tu->strings, Expr *, lit);
    sema_check_expr(s, lit);

    InitWrite *w = new_write(f, off, t);
    w->kind = IW_STRING;
    w->size = n;
    w->data = init->u.str.data;
    w->sym = lit->u.str.label;
    w->len = (uint32_t)n;
    w->wide = wide;
    w->is_const = true;
    if (n < cap)
        f->plan->needs_zero = true;
    if (t->kind == TY_ARRAY && t->len == 0) {
        uint64_t elems = n / esz;
        if (elems > f->plan->inferred_len)
            f->plan->inferred_len = elems;
    }
    return true;
}

static bool add_aggregate_expr(Flat *f, Type *t, uint64_t off, Expr *e)
{
    Sema *s = f->s;
    if (f->is_static) {
        diag_report(s->diag, ERR_INIT_NOT_CONST, e->loc);
        return false;
    }
    InitWrite *w = new_write(f, off, t);
    w->kind = IW_EXPR;
    w->value = e;
    w->is_const = false;
    return true;
}

/* Follows a designator chain, updating the type and offset. */
static bool resolve_designators(Flat *f, Type **t, uint64_t *off, Field **field,
                                Designator *d)
{
    Sema *s = f->s;
    while (d) {
        if (d->kind == DESG_INDEX) {
            if (!ty_is_array(*t)) {
                diag_report(s->diag, ERR_INIT_DESIGNATOR, d->index_expr ? d->index_expr->loc
                                                                       : SRC_LOC_NONE);
                return false;
            }
            Expr *ie = sema_check_expr(s, d->index_expr);
            d->index_expr = ie;
            int64_t v = 0;
            if (!const_eval_int(s, ie, &v) || v < 0) {
                diag_report(s->diag, ERR_NOT_CONST, ie->loc);
                return false;
            }
            if ((*t)->kind == TY_ARRAY && (*t)->len && (uint64_t)v >= (*t)->len) {
                diag_report(s->diag, ERR_TOO_MANY_INIT, ie->loc);
                return false;
            }
            *off += (uint64_t)v * ty_size((*t)->base);
            *t = (*t)->base;
            *field = NULL;
        } else {
            if (!ty_is_record(*t)) {
                diag_report(s->diag, ERR_INIT_DESIGNATOR, SRC_LOC_NONE);
                return false;
            }
            Field *fld = ty_field_find((*t)->rec, d->field);
            if (!fld) {
                diag_report(s->diag, ERR_NO_MEMBER, SRC_LOC_NONE, d->field,
                            ty_str(*t, s->arena));
                return false;
            }
            *off += fld->offset;
            *t = fld->type;
            *field = fld;
        }
        d = d->next;
    }
    return true;
}

/* True when the item initialises the whole sub-object by itself: a braced
   list, a string literal for a character array, or an expression of a
   compatible aggregate type. */
static bool item_is_whole(Flat *f, Type *t, const InitItem *item)
{
    Sema *s = f->s;
    switch (item->init->kind) {
    case IK_LIST:
        return true;
    case IK_STRING:
        return is_char_array(t) || is_wide_array(t);
    case IK_EXPR: {
        if (!ty_is_record(t) && !ty_is_array(t))
            return false;
        Expr *e = sema_check_expr(s, item->init->u.expr);
        return ty_compatible(ty_unqual(s->arena, t), ty_unqual(s->arena, e->type));
    }
    }
    return false;
}

/* Applies one item of a braced list to a sub-object. */
static bool fill_braced_item(Flat *f, Type *t, uint64_t off, InitItem *item, Field *field)
{
    Sema *s = f->s;
    Init *init = item->init;
    if (init->kind == IK_LIST) {
        if (ty_is_scalar(t))
            return add_scalar(f, t, off, init, field);
        Iter sub;
        sub.items = init->u.list.items;
        sub.n = init->u.list.n;
        sub.i = 0;
        return fill_aggregate(f, t, off, &sub, true);
    }
    if (init->kind == IK_STRING)
        return add_string(f, t, off, init);
    Expr *e = sema_check_expr(s, init->u.expr);
    if (ty_is_record(t) || ty_is_array(t)) {
        if (ty_compatible(ty_unqual(s->arena, t), ty_unqual(s->arena, e->type)))
            return add_aggregate_expr(f, t, off, e);
        diag_report(s->diag, ERR_INIT_TYPE, item->loc, ty_str(t, s->arena),
                    ty_str(e->type, s->arena));
        return false;
    }
    return add_scalar_expr(f, t, off, e, field);
}

static bool fill_aggregate(Flat *f, Type *t, uint64_t off, Iter *it, bool braced)
{
    Sema *s = f->s;

    if (ty_is_array(t)) {
        Type *elem = t->base;
        uint64_t esz = ty_size(elem);
        uint64_t len = t->kind == TY_ARRAY ? t->len : 0;
        uint64_t idx = 0, max_idx = 0;
        while (it->i < it->n) {
            InitItem *item = &it->items[it->i];
            if (item->desig) {
                if (item->desig->kind != DESG_INDEX) {
                    diag_report(s->diag, ERR_INIT_DESIGNATOR, item->loc);
                    it->i++;
                    continue;
                }
                Expr *ie = sema_check_expr(s, item->desig->index_expr);
                item->desig->index_expr = ie;
                int64_t v = 0;
                if (!const_eval_int(s, ie, &v) || v < 0) {
                    diag_report(s->diag, ERR_NOT_CONST, item->loc);
                    it->i++;
                    continue;
                }
                idx = (uint64_t)v;
                if (len && idx >= len) {
                    diag_report(s->diag, ERR_TOO_MANY_INIT, item->loc);
                    it->i++;
                    continue;
                }
                Type *sub = elem;
                uint64_t sub_off = off + idx * esz;
                Field *field = NULL;
                it->i++;
                if (!resolve_designators(f, &sub, &sub_off, &field, item->desig->next))
                    continue;
                if (!fill_braced_item(f, sub, sub_off, item, field))
                    return false;
                idx++;
                if (idx > max_idx)
                    max_idx = idx;
                continue;
            }
            if (len && idx >= len) {
                /* In an elided context the remaining items belong to the
                   enclosing object. */
                if (braced)
                    diag_report(s->diag, ERR_TOO_MANY_INIT, item->loc);
                break;
            }
            uint64_t sub_off = off + idx * esz;
            if (braced && item_is_whole(f, elem, item)) {
                it->i++;
                if (!fill_braced_item(f, elem, sub_off, item, NULL))
                    return false;
            } else if (!fill_object(f, elem, sub_off, it, false)) {
                return false;
            }
            idx++;
            if (idx > max_idx)
                max_idx = idx;
        }
        if (t->kind == TY_ARRAY && len == 0 && max_idx > f->plan->inferred_len)
            f->plan->inferred_len = max_idx;
        return true;
    }

    if (ty_is_record(t)) {
        Record *rec = t->rec;
        Field *fld = rec->fields;
        bool is_union = t->kind == TY_UNION;
        bool done = false;
        while (it->i < it->n && !done) {
            InitItem *item = &it->items[it->i];
            if (item->desig) {
                if (item->desig->kind != DESG_MEMBER) {
                    diag_report(s->diag, ERR_INIT_DESIGNATOR, item->loc);
                    it->i++;
                    continue;
                }
                Field *target = ty_field_find(rec, item->desig->field);
                if (!target) {
                    diag_report(s->diag, ERR_NO_MEMBER, item->loc, item->desig->field,
                                ty_str(t, s->arena));
                    it->i++;
                    continue;
                }
                Type *sub = target->type;
                uint64_t sub_off = off + target->offset;
                Field *field = target;
                it->i++;
                if (!resolve_designators(f, &sub, &sub_off, &field, item->desig->next))
                    continue;
                if (!fill_braced_item(f, sub, sub_off, item, field))
                    return false;
                fld = target->next;
                continue;
            }
            if (!fld) {
                if (braced)
                    diag_report(s->diag, ERR_TOO_MANY_INIT, item->loc);
                break;
            }
            uint64_t sub_off = off + fld->offset;
            if (braced && item_is_whole(f, fld->type, item)) {
                it->i++;
                if (!fill_braced_item(f, fld->type, sub_off, item, fld))
                    return false;
            } else if (!fill_object(f, fld->type, sub_off, it, false)) {
                return false;
            }
            fld = fld->next;
            if (is_union)
                done = true;
        }
        if (done && braced && it->i < it->n)
            diag_report(s->diag, ERR_TOO_MANY_INIT, it->items[it->i].loc);
        return true;
    }

    diag_report(s->diag, ERR_INIT_TYPE, SRC_LOC_NONE, ty_str(t, s->arena), "an initializer list");
    return false;
}

static bool fill_object(Flat *f, Type *t, uint64_t off, Iter *it, bool braced)
{
    Sema *s = f->s;
    (void)braced;
    if (it->i >= it->n) {
        f->plan->needs_zero = true;
        return true;
    }
    InitItem *item = &it->items[it->i];
    if (ty_is_scalar(t)) {
        if (item->desig)
            diag_report(s->diag, ERR_INIT_DESIGNATOR, item->loc);
        it->i++;
        return add_scalar(f, t, off, item->init, NULL);
    }
    if (item->init->kind == IK_LIST) {
        it->i++;
        Iter sub;
        sub.items = item->init->u.list.items;
        sub.n = item->init->u.list.n;
        sub.i = 0;
        return fill_aggregate(f, t, off, &sub, true);
    }
    if (item->init->kind == IK_STRING && (is_char_array(t) || is_wide_array(t))) {
        it->i++;
        return add_string(f, t, off, item->init);
    }
    if (item->init->kind == IK_EXPR) {
        Expr *e = sema_check_expr(s, item->init->u.expr);
        if (ty_compatible(ty_unqual(s->arena, t), ty_unqual(s->arena, e->type))) {
            it->i++;
            return add_aggregate_expr(f, t, off, e);
        }
    }
    return fill_aggregate(f, t, off, it, false);
}

void sema_plan_init(Sema *s, InitPlan *plan)
{
    vec_init(&plan->writes, s->arena, sizeof(InitWrite));
    plan->size = 0;
    plan->inferred_len = 0;
    plan->needs_zero = false;
}

bool sema_flatten_init(Sema *s, Type *type, Init *init, bool is_static, InitPlan *plan)
{
    Flat f;
    f.s = s;
    f.plan = plan;
    f.is_static = is_static;

    sema_resolve_type(s, type);
    plan->size = ty_size(type);
    plan->inferred_len = 0;
    plan->needs_zero = !ty_is_scalar(type);

    InitItem single;
    Iter it;
    bool ok;
    if (init->kind == IK_LIST && !ty_is_scalar(type)) {
        /* The list initialises the object directly. */
        it.items = init->u.list.items;
        it.n = init->u.list.n;
        it.i = 0;
        ok = fill_aggregate(&f, type, 0, &it, true);
        if (ok && it.i < it.n)
            diag_report(s->diag, ERR_TOO_MANY_INIT, it.items[it.i].loc);
    } else {
        /* A single initializer, or a braced list for a scalar. */
        memset(&single, 0, sizeof single);
        single.init = init;
        single.loc = init->loc;
        it.items = &single;
        it.n = 1;
        it.i = 0;
        ok = fill_object(&f, type, 0, &it, init->kind == IK_LIST);
    }
    return ok;
}
