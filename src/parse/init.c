#include "parse/parser.h"

#include <string.h>

static Designator *parse_designators(Parser *p)
{
    Designator *head = NULL;
    Designator *tail = NULL;
    for (;;) {
        Designator *d = NULL;
        if (p_is(p, P_LBRACKET)) {
            p_advance(p);
            Expr *index = parse_cond(p);
            p_expect(p, P_RBRACKET);
            d = (Designator *)arena_alloc(p->arena, sizeof(Designator), 8);
            d->kind = DESG_INDEX;
            d->index_expr = index;
        } else if (p_is(p, P_DOT)) {
            p_advance(p);
            if (p_cur(p)->kind != TK_IDENT || p_cur(p)->id != 0) {
                p_expect_desc(p, "a member name");
                break;
            }
            d = (Designator *)arena_alloc(p->arena, sizeof(Designator), 8);
            d->kind = DESG_MEMBER;
            d->field = p_cur(p)->text;
            p_advance(p);
        } else {
            break;
        }
        if (tail)
            tail->next = d;
        else
            head = d;
        tail = d;
    }
    if (head)
        p_expect(p, P_ASSIGN);
    return head;
}

Init *parse_initializer(Parser *p)
{
    SrcLoc loc = p_cur(p)->loc;

    if (p_is(p, P_LBRACE)) {
        p_advance(p);
        Init *list = ast_init_list(p->arena, loc);
        Vec items;
        vec_init(&items, p->arena, sizeof(InitItem));
        if (!p_is(p, P_RBRACE)) {
            for (;;) {
                InitItem item;
                memset(&item, 0, sizeof item);
                item.loc = p_cur(p)->loc;
                item.desig = parse_designators(p);
                item.init = parse_initializer(p);
                vec_push_val(&items, InitItem, item);
                if (!p_eat(p, P_COMMA))
                    break;
                if (p_is(p, P_RBRACE))
                    break; /* trailing comma */
            }
        }
        p_expect(p, P_RBRACE);
        list->u.list.items = vec_data(&items, InitItem);
        list->u.list.n = vec_len(&items);
        return list;
    }

    if (p_cur(p)->kind == TK_STRING) {
        Token *t = p_cur(p);
        p_advance(p);
        return ast_init_string(p->arena, t->v.str.data, t->v.str.len,
                               (t->flags & TF_WIDE) != 0, loc);
    }

    Expr *e = parse_assignment(p);
    return ast_init_expr(p->arena, e, loc);
}
