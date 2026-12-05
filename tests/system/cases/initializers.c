/* Initialisers, storage duration and compound literals. */
#include <stdio.h>

struct Point { int x, y; };
struct Outer {
    int tag;
    struct Point pair;
    int tail[3];
};

static struct Outer g_outer = { 1, { 2, 3 }, { 4, 5, 6 } };
static struct Outer g_designated = { .tail = { [1] = 9 }, .pair = { .y = 11 }, .tag = 12 };
static int g_sparse[10] = { [9] = 1, [4] = 2 };
static const char *g_strings[] = { "one", "two", "three" };
static int g_2d[2][3] = { { 1, 2 }, { 4 } };
static char g_exact[4] = "abc";
static double g_floats[3] = { 1.5, 2, 3.25 };
static int g_tentative;

static int next_id(void)
{
    static int id = 100;
    return id++;
}

int main(void)
{
    printf("outer %d %d %d %d %d %d\n", g_outer.tag, g_outer.pair.x, g_outer.pair.y,
           g_outer.tail[0], g_outer.tail[1], g_outer.tail[2]);
    printf("designated %d %d %d %d %d %d\n", g_designated.tag, g_designated.pair.x,
           g_designated.pair.y, g_designated.tail[0], g_designated.tail[1],
           g_designated.tail[2]);
    printf("sparse %d %d %d %d\n", g_sparse[0], g_sparse[4], g_sparse[9], g_sparse[5]);
    printf("strings %s %s %s\n", g_strings[0], g_strings[1], g_strings[2]);
    printf("2d %d %d %d %d\n", g_2d[0][0], g_2d[0][2], g_2d[1][0], g_2d[1][2]);
    printf("exact %zu %d %d\n", sizeof g_exact, g_exact[3], g_exact[0]);
    printf("floats %g %g %g\n", g_floats[0], g_floats[1], g_floats[2]);
    printf("tentative %d\n", g_tentative);

    struct Point local = { .y = 7, .x = 6 };
    printf("local %d %d\n", local.x, local.y);
    struct Point *cl = &(struct Point){ 21, 22 };
    printf("compound %d %d\n", cl->x, cl->y);
    int *cla = (int[5]){ 1, 2, 3, 4, 5 };
    printf("compound_array %d %d %d\n", cla[0], cla[2], cla[4]);
    int nested[2][2][2] = { { { 1, 2 }, { 3, 4 } }, { { 5, 6 } } };
    printf("nested %d %d %d %d\n", nested[0][0][1], nested[0][1][0], nested[1][0][1],
           nested[1][1][0]);
    printf("ids %d %d %d\n", next_id(), next_id(), next_id());
    return 0;
}
