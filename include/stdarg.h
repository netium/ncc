/* stdarg.h -- variable arguments (C99 7.15)
 *
 * va_list has the layout the system C library expects, so variadic
 * functions can be passed to and from vprintf and friends. */
#ifndef _NCC_STDARG_H
#define _NCC_STDARG_H

typedef __builtin_va_list va_list;

#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)
#define va_copy(dst, src) __builtin_va_copy(dst, src)

#endif /* _NCC_STDARG_H */
