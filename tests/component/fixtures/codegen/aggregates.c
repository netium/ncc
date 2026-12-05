/* Structs, unions and bit-fields across the ABI boundary. */
struct Point {
    int x, y;
};
struct Pair {
    double a, b;
};
struct Mixed {
    int i;
    double d;
};
struct Small {
    char a, b, c;
};
struct Big {
    int v[8];
};
struct Bits {
    unsigned a : 3;
    unsigned b : 5;
    signed int c : 4;
};
union Value {
    int i;
    float f;
    char bytes[4];
};

struct Point make_point(int x, int y)
{
    struct Point p;
    p.x = x;
    p.y = y;
    return p;
}

int point_sum(struct Point p) { return p.x + p.y; }

struct Pair make_pair(double a, double b)
{
    struct Pair p = { a, b };
    return p;
}

double pair_sum(struct Pair p) { return p.a + p.b; }

struct Mixed make_mixed(int i, double d)
{
    struct Mixed m = { i, d };
    return m;
}

double mixed_sum(struct Mixed m) { return m.i + m.d; }

struct Small make_small(char a, char b, char c)
{
    struct Small s = { a, b, c };
    return s;
}

int small_sum(struct Small s) { return s.a + s.b + s.c; }

struct Big make_big(int seed)
{
    struct Big b;
    for (int i = 0; i < 8; i++)
        b.v[i] = seed + i;
    return b;
}

int big_sum(struct Big b)
{
    int total = 0;
    for (int i = 0; i < 8; i++)
        total += b.v[i];
    return total;
}

int bits_total(struct Bits b) { return (int)b.a + (int)b.b + b.c; }

int main(void)
{
    int failures = 0;
    struct Point p = make_point(3, 4);
    if (p.x != 3 || p.y != 4 || point_sum(p) != 7)
        failures++;
    struct Pair pr = make_pair(1.5, 2.25);
    if (pr.a != 1.5 || pr.b != 2.25 || pair_sum(pr) != 3.75)
        failures++;
    struct Mixed m = make_mixed(2, 0.5);
    if (m.i != 2 || m.d != 0.5 || mixed_sum(m) != 2.5)
        failures++;
    struct Small s = make_small(1, 2, 3);
    if (s.a != 1 || s.b != 2 || s.c != 3 || small_sum(s) != 6)
        failures++;
    struct Big b = make_big(10);
    if (big_sum(b) != 10 + 11 + 12 + 13 + 14 + 15 + 16 + 17)
        failures++;
    struct Bits bits;
    bits.a = 5;
    bits.b = 20;
    bits.c = -3;
    if (bits_total(bits) != 5 + 20 - 3)
        failures++;
    union Value v;
    v.i = 0;
    v.f = 1.0f;
    if (v.bytes[3] != 0x3f || v.bytes[2] != (char)0x80)
        failures++;
    return failures;
}
