/* Aggregates across the ABI boundary: registers, memory, unions, bit-fields. */
#include <stdio.h>
#include <string.h>

struct Point { int x, y; };
struct Pair { double a, b; };
struct Mixed { int i; double d; };
struct Small { char a, b, c; };
struct Big { int v[8]; };
struct Bits { unsigned a : 3; unsigned b : 5; signed int c : 4; };
union Value { int i; float f; char bytes[4]; };

static struct Point make_point(int x, int y) { struct Point p = { x, y }; return p; }
static int point_sum(struct Point p) { return p.x + p.y; }
static struct Pair make_pair(double a, double b) { struct Pair p = { a, b }; return p; }
static double pair_sum(struct Pair p) { return p.a + p.b; }
static struct Mixed make_mixed(int i, double d) { struct Mixed m = { i, d }; return m; }
static double mixed_sum(struct Mixed m) { return m.i + m.d; }
static struct Small make_small(char a, char b, char c) { struct Small s = { a, b, c }; return s; }
static int small_sum(struct Small s) { return s.a + s.b + s.c; }
static struct Big make_big(int seed)
{
    struct Big b;
    for (int i = 0; i < 8; i++)
        b.v[i] = seed + i;
    return b;
}
static int big_sum(struct Big b)
{
    int t = 0;
    for (int i = 0; i < 8; i++)
        t += b.v[i];
    return t;
}
static int bits_total(struct Bits b) { return (int)b.a + (int)b.b + b.c; }
static double many(int a, double b, int c, double d, int e, double f, int g, double h)
{
    return a + b + c + d + e + f + g + h;
}

int main(void)
{
    struct Point p = make_point(3, 4);
    printf("point %d %d %d\n", p.x, p.y, point_sum(p));
    struct Pair pr = make_pair(1.5, 2.25);
    printf("pair %g %g %g\n", pr.a, pr.b, pair_sum(pr));
    struct Mixed m = make_mixed(2, 0.5);
    printf("mixed %d %g %g\n", m.i, m.d, mixed_sum(m));
    struct Small s = make_small(1, 2, 3);
    printf("small %d %d %d %d\n", s.a, s.b, s.c, small_sum(s));
    struct Big b = make_big(10);
    printf("big %d %d\n", b.v[0], big_sum(b));
    struct Bits bits;
    memset(&bits, 0, sizeof bits);
    bits.a = 5;
    bits.b = 20;
    bits.c = -3;
    printf("bits %u %u %d %d %zu\n", bits.a, bits.b, bits.c, bits_total(bits), sizeof bits);
    union Value v;
    v.i = 0;
    v.f = 1.0f;
    printf("union %x %d %d\n", v.i, v.bytes[0], v.bytes[3]);
    printf("many %g\n", many(1, 2.5, 3, 4.5, 5, 6.5, 7, 8.5));
    struct Point copy = p;
    copy.x = 99;
    printf("copy %d %d\n", p.x, copy.x);
    printf("sizes %zu %zu %zu %zu %zu\n", sizeof(struct Point), sizeof(struct Pair),
           sizeof(struct Mixed), sizeof(struct Small), sizeof(struct Big));
    return 0;
}
