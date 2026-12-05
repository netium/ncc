/* errno.h -- errors (C99 7.5) */
#ifndef _NCC_ERRNO_H
#define _NCC_ERRNO_H

#if defined(__APPLE__)
extern int *__error(void);
#define errno (*__error())
#else
extern int *__errno_location(void);
#define errno (*__errno_location())
#endif

#define EDOM 33
#define ERANGE 34
#define EILSEQ 84

#endif /* _NCC_ERRNO_H */
