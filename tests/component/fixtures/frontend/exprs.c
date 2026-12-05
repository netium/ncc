/* Expressions, conversions and operators. */
int g;
long gl;
unsigned gu;
char gc;
short gs;
float gf;
double gd;
int ga[4];
int *gp;
struct S {
    int x;
    int y;
} gs1, *gsp;

int arith(void)
{
    int i = g + 1;
    (void)0;
    long l = gl * 2;
    unsigned u = gu - 1;
    char c = gc + gc;
    short s = gs * gs;
    float f = gf + g;
    double d = gd / 2.0;
    i += 3;
    i -= 1;
    i *= 2;
    i /= 2;
    i %= 7;
    i <<= 2;
    i >>= 1;
    i &= 0xff;
    i |= 0x10;
    i ^= 0x01;
    return (int)(i + l + (long)u + c + s + (int)f + (int)d);
}

int logic(void)
{
    int a = !g;
    int b = -g;
    int c = ~g;
    int d = +g;
    int e = g && gl;
    int f = g || gl;
    int h = g ? 1 : 2;
    int i = (g < gl) + (g > gl) + (g <= gl) + (g >= gl) + (g == gl) + (g != gl);
    return a + b + c + d + e + f + h + i;
}

int incdec(void)
{
    int i = 0;
    int a = i++;
    int b = ++i;
    int c = i--;
    int d = --i;
    return a + b + c + d;
}

int pointers(void)
{
    int *p = ga;
    int *q = &ga[2];
    int *r = p + 1;
    long diff = q - p;
    int v = *p;
    int w = p[1];
    int (*pa)[4] = &ga;
    int x = (*pa)[0];
    void *vp = p;
    int *back = vp;
    return (int)diff + v + w + x + (back == p) + (r != 0) + (vp != 0);
}

int members(void)
{
    struct S s = {1, 2};
    struct S *p = &s;
    int a = s.x;
    int b = p->y;
    p->x = a + b;
    return s.x;
}

int sizes(void)
{
    unsigned long a = sizeof(int);
    unsigned long b = sizeof(char);
    unsigned long c = sizeof(struct S);
    unsigned long d = sizeof ga;
    unsigned long e = sizeof g;
    unsigned long f = sizeof(int[3]);
    return (int)(a + b + c + d + e + f);
}

static inline int inline_fn(int x) { return x + 1; }

int calls(void)
{
    int a = inline_fn(1);
    return a;
}

int compound(void)
{
    int *p = (int[]){1, 2, 3};
    struct S s = (struct S){.x = 1, .y = 2};
    return p[0] + s.x + s.y;
}

int comma_and_cast(void)
{
    int a = (g, gl);
    double d = (double)g;
    int i = (int)gd;
    char c = (char)g;
    unsigned u = (unsigned)gl;
    void *v = (void *)gp;
    return a + i + c + (int)u + (v != 0) + (int)d;
}
