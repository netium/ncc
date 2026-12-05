#include "util/intern.h"

#include <string.h>

void intern_init(InternTable *t, Arena *a)
{
    t->arena = a;
    map_init(&t->map, a, true);
}

const char *intern(InternTable *t, const char *s, size_t len)
{
    void *v = map_get_str(&t->map, s, len);
    if (v)
        return (const char *)v;
    char *copy = (char *)arena_alloc(t->arena, len + 1, 1);
    if (len)
        memcpy(copy, s, len);
    copy[len] = '\0';
    map_put_str(&t->map, copy, len, copy);
    return copy;
}

const char *intern_cstr(InternTable *t, const char *s)
{
    return intern(t, s, strlen(s));
}
