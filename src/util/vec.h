/* Growable array whose storage lives in an arena. */
#ifndef NCC_UTIL_VEC_H
#define NCC_UTIL_VEC_H

#include <stddef.h>

#include "util/arena.h"

typedef struct Vec {
    Arena *arena;
    void  *data;
    size_t len;
    size_t cap;
    size_t elem;
} Vec;

void  vec_init(Vec *v, Arena *a, size_t elem_size);
void *vec_push(Vec *v); /* returns a zeroed slot for the new element */
void *vec_at(const Vec *v, size_t i);
void  vec_reserve(Vec *v, size_t n);
void  vec_clear(Vec *v);
void  vec_pop(Vec *v);

#define vec_len(v)              ((v)->len)
#define vec_get(v, T, i)        (*(T *)vec_at((v), (i)))
#define vec_push_val(v, T, val) (*(T *)vec_push(v) = (val))
#define vec_data(v, T)          ((T *)(v)->data)
#define vec_last(v, T)          (*(T *)vec_at((v), (v)->len - 1))

#endif /* NCC_UTIL_VEC_H */
