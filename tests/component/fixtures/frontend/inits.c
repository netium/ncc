/* Initializers. */
void g_uses(int x);

int scalar = 42;
int folded = 1 + 2 * 3;
double dbl = 1.5;
char ch = 'x';
const char *str = "hello";
char array[] = "abc";
char sized[8] = "hi";

int ints[5] = {1, 2, 3};
int sparse[8] = {[7] = 1, [2] = 2, [0] = 3};
int nested[2][3] = {{1, 2, 3}, {4, 5, 6}};
int elided[2][3] = {1, 2, 3, 4, 5, 6};
int trailing[3] = {1, 2, 3,};

struct Point {
    int x;
    int y;
};

struct Point p1 = {1, 2};
struct Point p2 = {.y = 2, .x = 1};
struct Point p3 = {1};
struct Point p4;

struct Line {
    struct Point from;
    struct Point to;
};

struct Line l1 = {{1, 2}, {3, 4}};
struct Line l2 = {1, 2, 3, 4};
struct Line l3 = {.to = {.y = 9}};

union U {
    int i;
    char c[4];
};

union U u1 = {1};
union U u2 = {.c = {1, 2}};

struct Bits {
    unsigned a : 3;
    unsigned b : 5;
};

struct Bits bits = {1, 2};

int *addr = &scalar;
int *elem = &ints[2];
char *field = &array[1];
int *null_ptr = 0;
int (*fn_ptr)(void);

struct Point *pp = &p1;
long offset = (long)&((struct Point *)0)->y;

void locals(void)
{
    int a = 1;
    int b[3] = {1, 2, 3};
    struct Point p = {1, 2};
    struct Point q = {.y = 1};
    char s[4] = "abc";
    int c[2][2] = {{1, 2}, {3, 4}};
    union U u = {5};
    a += b[0] + p.x + q.y + s[0] + c[1][1] + u.i;
    g_uses(a);
}

