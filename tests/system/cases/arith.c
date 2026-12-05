/* Integer arithmetic, promotions and conversions. */
#include <stdio.h>
#include <limits.h>

int main(void)
{
    signed char sc = -100;
    unsigned char uc = 200;
    short sh = -30000;
    unsigned short ush = 60000;
    int i = -123456;
    unsigned ui = 4000000000u;
    long l = -1234567890123L;
    unsigned long ul = 18000000000000000000UL;
    long long ll = -9007199254740993LL;
    unsigned long long ull = 18446744073709551615ULL;

    printf("%d %u %d %u\n", sc, uc, sh, ush);
    printf("%d %u %ld %lu %lld %llu\n", i, ui, l, ul, ll, ull);
    printf("promote %d %d %d %d\n", sc + uc, sh + ush, uc * 2, sc * 2);
    printf("div %d %d %u %u\n", i / 7, i % 7, ui / 7u, ui % 7u);
    printf("divl %ld %ld %lu %lu\n", l / 1000, l % 1000, ul / 3, ul % 3);
    printf("divll %lld %lld %llu %llu\n", ll / 3, ll % 3, ull / 3, ull % 3);
    printf("shift %d %d %u\n", i >> 3, i << 2, ui >> 3);
    printf("bit %d %d %d %d\n", i & 0xff, i | 0xf0, i ^ 0xffff, ~i);
    printf("cmp %d %d %d %d\n", i < 0, ui > 2000000000u, l < 0, ull > 100ULL);
    printf("wrap %u %d\n", (unsigned)-1, (int)(char)(unsigned)-1);
    printf("conv %ld %d %u %lld\n", (long)i, (int)l, (unsigned)l, (long long)ui);
    printf("limits %d %d %ld %lld %u %llu\n", INT_MAX, INT_MIN, LONG_MAX, LLONG_MIN, UINT_MAX,
           ULLONG_MAX);
    printf("oct %d hex %d char %d\n", 010, 0x1f, 'A');
    return 0;
}
