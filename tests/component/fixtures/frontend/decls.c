/* Declarations, declarators, typedefs and tags. */
typedef int Int;
typedef Int *IntPtr;
typedef int (*Fn)(int, char);

int g_int;
static int s_int;
extern int e_int;
const volatile int cv_int = 1;
unsigned long long ull;
long double ld;
_Bool flag;

int *p;
int **pp;
int a10[10];
int a2d[3][4];
int *ap[5];
int (*pa)[5];
int (*fp)(void);
int (*fpa[2])(char);
char *const cp = 0;
const char *volatile vcp;

Int ti;
IntPtr tip;
Fn fn;

struct Point {
    int x;
    int y;
};

struct Point origin;
struct Point *ppoint;
struct Nested {
    struct Point p;
    char tag;
    struct Nested *next;
};

union Value {
    int i;
    float f;
    char bytes[4];
};

enum Color { RED, GREEN = 5, BLUE, PURPLE = -1 };

struct Bits {
    unsigned a : 3;
    unsigned b : 5;
    int c : 20;
    unsigned : 0;
    unsigned d : 1;
};

struct Flex {
    int n;
    char data[];
};

int func(int a, char b, double c);
int variadic(const char *fmt, ...);
int noargs();
int old_style(a, b);
void param_adjust(int a[3], int (*g)(void), int m[2][3]);

static inline int inline_fn(int x)
{
    return x + 1;
}

int tentative;
int tentative;
int tentative = 3;

int use_decls(void)
{
    return s_int + inline_fn(1) + g_int + ti + *tip;
}
