# 1 "tests/component/fixtures/cpp/headers.c"
# 1 "/Users/bzhou/source/repos/ncc/build/../include/stdbool.h" 1
# 5 "/Users/bzhou/source/repos/ncc/build/../include/stddef.h" 2
# 1 "/Users/bzhou/source/repos/ncc/build/../include/stddef.h" 1




typedef unsigned long size_t;
typedef long ptrdiff_t;
typedef int wchar_t;
# 6 "/Users/bzhou/source/repos/ncc/build/../include/stdint.h" 2
# 1 "/Users/bzhou/source/repos/ncc/build/../include/limits.h" 1
# 6 "/Users/bzhou/source/repos/ncc/build/../include/stdint.h" 2
# 1 "/Users/bzhou/source/repos/ncc/build/../include/stdint.h" 1





typedef signed char int8_t;
typedef short int16_t;
typedef int int32_t;
typedef long int64_t;
typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int uint32_t;
typedef unsigned long uint64_t;


typedef signed char int_least8_t;
typedef short int_least16_t;
typedef int int_least32_t;
typedef long int_least64_t;
typedef unsigned char uint_least8_t;
typedef unsigned short uint_least16_t;
typedef unsigned int uint_least32_t;
typedef unsigned long uint_least64_t;


typedef signed char int_fast8_t;
typedef long int_fast16_t;
typedef long int_fast32_t;
typedef long int_fast64_t;
typedef unsigned char uint_fast8_t;
typedef unsigned long uint_fast16_t;
typedef unsigned long uint_fast32_t;
typedef unsigned long uint_fast64_t;


typedef long intptr_t;
typedef unsigned long uintptr_t;
typedef long intmax_t;
typedef unsigned long uintmax_t;
# 7 "tests/component/fixtures/cpp/headers.c" 2
_Bool flag = 1;
size_t n = sizeof(int);
int big = 2147483647;
long wide = 9223372036854775807L;
int64_t fixed = 42L;
