/* Stable textual dump of the typed syntax tree, used by -dump-ast and by
   the golden tests. */
#ifndef NCC_AST_AST_PRINT_H
#define NCC_AST_AST_PRINT_H

#include <stdio.h>

#include "ast/ast.h"
#include "util/strbuf.h"

void ast_print(StrBuf *sb, const TranslationUnit *tu, Arena *arena);
void ast_print_expr(StrBuf *sb, const Expr *e, int depth, Arena *arena);
void ast_print_stmt(StrBuf *sb, const Stmt *st, int depth, Arena *arena);
void ast_print_decl(StrBuf *sb, const Decl *d, int depth, Arena *arena);

#endif /* NCC_AST_AST_PRINT_H */
