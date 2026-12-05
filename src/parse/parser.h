/* Recursive-descent parser: declarations, declarators, expressions,
   statements and initializers. */
#ifndef NCC_PARSE_PARSER_H
#define NCC_PARSE_PARSER_H

#include <stdbool.h>
#include <stddef.h>

#include "ast/ast.h"
#include "ctx.h"
#include "lex/token.h"
#include "parse/scope.h"

typedef struct SwitchCtx {
    CaseLabel        *cases;
    CaseLabel        *last_case;
    CaseLabel        *default_;
    struct SwitchCtx *parent;
} SwitchCtx;

typedef struct Parser {
    CompilerContext *ctx;
    Arena           *arena;
    InternTable     *intern;
    Diag            *diag;
    Token           *toks;
    size_t           n;
    size_t           pos;
    Scope           *scope;
    TranslationUnit *tu;
    int              loop_depth;
    int              switch_depth;
    SwitchCtx       *cur_switch;
    Vec              labels; /* const char *: labels defined in this function */
    Vec              gotos;  /* const char *: gotos in this function */
    const char      *func_name;
    bool             in_function;
    bool             quiet; /* speculative parse: suppress diagnostics */
} Parser;

typedef struct DeclSpec {
    StorageClass sc;
    unsigned     quals;
    bool         is_inline;
    bool         has_type;
    bool         has_storage;
} DeclSpec;

Parser          *parser_create(CompilerContext *ctx, Token *toks, size_t n);
TranslationUnit *parse_translation_unit(Parser *p);

/* Token access (parser.c). */
Token *p_cur(Parser *p);
Token *p_peek(Parser *p, size_t k);
bool   p_is(Parser *p, Punct pu);
bool   p_is_kw(Parser *p, Keyword kw);
bool   p_eat(Parser *p, Punct pu);
bool   p_eat_kw(Parser *p, Keyword kw);
bool   p_expect(Parser *p, Punct pu);
bool   p_expect_desc(Parser *p, const char *what);
void   p_advance(Parser *p);
void   p_error(Parser *p, DiagId id, ...);
void   p_error_at(Parser *p, SrcLoc loc, DiagId id, ...);
bool   p_is_typedef_name(Parser *p, const Token *t);
bool   p_starts_declaration(Parser *p);
void   p_skip_to(Parser *p, Punct a, Punct b);

/* Declarations (parser.c). */
Type *parse_decl_specs(Parser *p, DeclSpec *spec);
Type *parse_type_name(Parser *p);
Type *parse_declarator(Parser *p, Type *base, const char **name, SrcLoc *name_loc);
Decl *parse_declaration(Parser *p, bool file_scope, bool *is_func_def, Vec *decls);
Decl *p_declare(Parser *p, Decl *d);

/* Expressions (expr.c). */
Expr *parse_expression(Parser *p);
Expr *parse_assignment(Parser *p);
Expr *parse_cond(Parser *p);
Expr *parse_cast(Parser *p);
Expr *parse_unary(Parser *p);
Expr *parse_postfix(Parser *p);
bool   p_try_type_name(Parser *p, Type **out);

/* Statements (stmt.c). */
Stmt *parse_statement(Parser *p);
Stmt *parse_compound_in(Parser *p, Scope *scope);
Stmt *parse_block_items(Parser *p, SrcLoc loc);

/* Initializers (init.c). */
Init *parse_initializer(Parser *p);

#endif /* NCC_PARSE_PARSER_H */
