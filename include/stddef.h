/* stddef.h -- common definitions (C99 7.17) */
#ifndef _NCC_STDDEF_H
#define _NCC_STDDEF_H

typedef unsigned long size_t;
typedef long ptrdiff_t;
typedef int wchar_t;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define offsetof(type, member) ((size_t) & (((type *)0)->member))

#endif /* _NCC_STDDEF_H */
