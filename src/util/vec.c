#include "util/vec.h"

#include <string.h>

static size_t vec_align(size_t elem)
{
    if (elem >= 16)
        return 16;
    if (elem >= 8)
        return 8;
    if (elem >= 4)
        return 4;
    if (elem >= 2)
        return 2;
    return 1;
}

void vec_init(Vec *v, Arena *a, size_t elem_size)
{
    v->arena = a;
    v->data = NULL;
    v->len = 0;
    v->cap = 0;
    v->elem = elem_size;
}

void vec_reserve(Vec *v, size_t n)
{
    if (n <= v->cap)
        return;
    size_t ncap = v->cap ? v->cap * 2 : 8;
    while (ncap < n)
        ncap *= 2;
    void *nd = arena_alloc(v->arena, ncap * v->elem, vec_align(v->elem));
    if (v->len)
        memcpy(nd, v->data, v->len * v->elem);
    v->data = nd;
    v->cap = ncap;
}

void *vec_push(Vec *v)
{
    if (v->len == v->cap)
        vec_reserve(v, v->len + 1);
    void *p = (char *)v->data + v->len * v->elem;
    v->len++;
    memset(p, 0, v->elem);
    return p;
}

void *vec_at(const Vec *v, size_t i)
{
    return (char *)v->data + i * v->elem;
}

void vec_clear(Vec *v)
{
    v->len = 0;
}

void vec_pop(Vec *v)
{
    if (v->len)
        v->len--;
}
