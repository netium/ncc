#include "parse/scope.h"

Scope *scope_push(Arena *a, Scope *parent, bool is_proto)
{
    Scope *s = (Scope *)arena_alloc(a, sizeof(Scope), 8);
    s->parent = parent;
    map_init(&s->names, a, false);
    map_init(&s->tags, a, false);
    vec_init(&s->decls, a, sizeof(Decl *));
    s->is_proto = is_proto;
    s->has_vla = false;
    s->depth = parent ? parent->depth + 1 : 0;
    return s;
}

Decl *scope_lookup_local(const Scope *s, const char *name)
{
    return (Decl *)map_get(&s->names, name);
}

Decl *scope_lookup(const Scope *s, const char *name)
{
    for (; s; s = s->parent) {
        Decl *d = (Decl *)map_get(&s->names, name);
        if (d)
            return d;
    }
    return NULL;
}

Decl *scope_declare(Scope *s, Decl *d)
{
    Decl *old = (Decl *)map_get(&s->names, d->name);
    map_put(&s->names, d->name, d);
    vec_push_val(&s->decls, Decl *, d);
    return old;
}

Type *scope_lookup_tag_local(const Scope *s, const char *name)
{
    return (Type *)map_get(&s->tags, name);
}

Type *scope_lookup_tag(const Scope *s, const char *name)
{
    for (; s; s = s->parent) {
        Type *t = (Type *)map_get(&s->tags, name);
        if (t)
            return t;
    }
    return NULL;
}

void scope_declare_tag(Scope *s, const char *name, Type *t)
{
    map_put(&s->tags, name, t);
}
