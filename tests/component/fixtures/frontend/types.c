/* Types: records, enumerations, bit-fields, flexible arrays, VLAs. */
struct Empty_Check {
    int a;
};

struct Layout {
    char c;
    int i;
    double d;
    char tail;
};

struct Nested {
    struct Layout inner;
    int after;
};

union Overlap {
    struct Layout l;
    char bytes[32];
};

enum Flags { F_A = 1, F_B = 2, F_C = 4, F_ALL = F_A | F_B | F_C };

struct Bitfields {
    _Bool flag : 1;
    char small : 4;
    short medium : 9;
    int large : 20;
    long long huge : 40;
    unsigned : 0;
    int after : 3;
};

struct Flex {
    int count;
    double values[];
};

typedef struct Flex Flex;

int sizeof_layout(void)
{
    return (int)sizeof(struct Layout);
}

int offsets(void)
{
    return (int)((char *)&((struct Layout *)0)->i - (char *)0);
}

int flex_use(struct Flex *f)
{
    return f->count + (int)f->values[0];
}

int vla(int n, int m)
{
    int a[n];
    int b[n][m];
    unsigned long sa = sizeof a;
    unsigned long sb = sizeof b;
    unsigned long se = sizeof a[0];
    a[0] = 1;
    b[0][0] = 2;
    return (int)(sa + sb + se) + a[0] + b[0][0];
}

int vla_param(int n, int a[n])
{
    return a[0] + (int)sizeof a;
}

int vla_loop(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++) {
        int tmp[n];
        tmp[0] = i;
        total += tmp[0];
    }
    return total;
}

int vla_pointer(int n)
{
    int a[n];
    int (*p)[n] = &a;
    return (*p)[0];
}

enum Color { RED, GREEN, BLUE };

int enum_use(enum Color c)
{
    switch (c) {
    case RED:
        return 0;
    case GREEN:
        return 1;
    default:
        return 2;
    }
}
