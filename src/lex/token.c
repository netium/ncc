#include "lex/token.h"

#include <string.h>

#include "util/arena.h"

static const char *const punct_names[P_PUNCT_COUNT] = {
    "",
#define X(id, s) s,
    PUNCT_LIST(X)
#undef X
};

static const char *const keyword_names[KW_KEYWORD_COUNT] = {
    "",
#define X(id, s) s,
    KEYWORD_LIST(X)
#undef X
};

const char *punct_str(Punct p)
{
    return p > P_NONE && p < P_PUNCT_COUNT ? punct_names[p] : "?";
}

const char *keyword_str(Keyword k)
{
    return k > KW_NONE && k < KW_KEYWORD_COUNT ? keyword_names[k] : "?";
}

/* The keyword list is in strcmp order, so a binary search works. */
Keyword keyword_lookup(const char *s, size_t len)
{
    int lo = 1, hi = KW_KEYWORD_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const char *k = keyword_names[mid];
        size_t klen = strlen(k);
        size_t n = len < klen ? len : klen;
        int c = memcmp(s, k, n);
        if (c == 0)
            c = len < klen ? -1 : (len > klen ? 1 : 0);
        if (c == 0)
            return (Keyword)mid;
        if (c < 0)
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return KW_NONE;
}

const char *token_kind_str(TokenKind k)
{
    switch (k) {
    case TK_EOF:
        return "end of file";
    case TK_IDENT:
        return "identifier";
    case TK_NUMBER:
        return "number";
    case TK_CHAR:
        return "character constant";
    case TK_STRING:
        return "string literal";
    case TK_PUNCT:
        return "punctuator";
    case TK_HEADER_NAME:
        return "header name";
    case TK_OTHER:
        return "stray character";
    case TK_COMMENT:
        return "comment";
    default:
        return "token";
    }
}

const char *token_desc(const Token *t, Arena *arena)
{
    switch (t->kind) {
    case TK_EOF:
        return "end of file";
    case TK_IDENT:
        return arena_printf(arena, "identifier '%s'", t->text);
    case TK_NUMBER:
        return arena_printf(arena, "number '%s'", t->text);
    case TK_CHAR:
        return arena_printf(arena, "character constant %s", t->text);
    case TK_STRING:
        return arena_printf(arena, "string literal %s", t->text);
    case TK_PUNCT:
        return arena_printf(arena, "'%s'", punct_str((Punct)t->id));
    case TK_HEADER_NAME:
        return arena_printf(arena, "header name %s", t->text);
    case TK_COMMENT:
        return "comment";
    case TK_PLACEMARKER:
        return "placemarker";
    default:
        return arena_printf(arena, "stray character '%s'", t->text);
    }
}

bool hs_contains(const HideSet *hs, const char *name)
{
    for (; hs; hs = hs->next)
        if (hs->name == name)
            return true;
    return false;
}

HideSet *hs_add(Arena *a, HideSet *hs, const char *name)
{
    if (hs_contains(hs, name))
        return hs;
    HideSet *n = (HideSet *)arena_alloc(a, sizeof(HideSet), 8);
    n->name = name;
    n->next = hs;
    return n;
}

HideSet *hs_union(Arena *a, HideSet *x, HideSet *y)
{
    HideSet *r = x;
    for (; y; y = y->next)
        r = hs_add(a, r, y->name);
    return r;
}

HideSet *hs_intersect(Arena *a, HideSet *x, HideSet *y)
{
    HideSet *r = NULL;
    for (; x; x = x->next)
        if (hs_contains(y, x->name))
            r = hs_add(a, r, x->name);
    return r;
}
