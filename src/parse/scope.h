/* Scopes: ordinary identifiers, tags, and declarations in source order. */
#ifndef NCC_PARSE_SCOPE_H
#define NCC_PARSE_SCOPE_H

#include "ast/ast.h"
#include "util/arena.h"
#include "util/hashmap.h"
#include "util/vec.h"

typedef struct Scope {
    struct Scope *parent;
    HashMap       names;    /* interned name -> Decl * */
    HashMap       tags;     /* interned name -> Type * (record or enum) */
    Vec           decls;    /* Decl *, in declaration order */
    bool          is_proto; /* function prototype scope */
    bool          has_vla;  /* a variably modified type is declared here */
    unsigned      depth;    /* nesting depth, 0 for the file scope */
} Scope;

Scope *scope_push(Arena *a, Scope *parent, bool is_proto);

Decl *scope_lookup(const Scope *s, const char *name);
Decl *scope_lookup_local(const Scope *s, const char *name);

/* Declares d and returns the previous declaration of the same name in this
   scope, or NULL. */
Decl *scope_declare(Scope *s, Decl *d);

Type *scope_lookup_tag(const Scope *s, const char *name);
Type *scope_lookup_tag_local(const Scope *s, const char *name);
void  scope_declare_tag(Scope *s, const char *name, Type *t);

#endif /* NCC_PARSE_SCOPE_H */
