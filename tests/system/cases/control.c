/* Loops, switch, goto and short-circuit evaluation. */
#include <stdio.h>

static int dense(int x)
{
    switch (x) {
    case 0: case 1: case 2: return 1;
    case 3: case 4: case 5: return 2;
    case 6: case 7: return 3;
    default: return 0;
    }
}

static int sparse(int x)
{
    switch (x) {
    case 1: return 10;
    case 1000: return 20;
    case -5: return 30;
    default: return 40;
    }
}

static int fallthrough(int x)
{
    int total = 0;
    switch (x) {
    case 1:
        total += 1;
        /* fall through */
    case 2:
        total += 2;
        break;
    case 3:
        total += 4;
        break;
    }
    return total;
}

static int loops(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++) {
        if (i == 2)
            continue;
        if (i == n - 1)
            break;
        total += i;
    }
    int j = 0;
    while (j < 3) {
        total += 10;
        j++;
    }
    int k = 0;
    do {
        total += 100;
        k++;
    } while (k < 2);
    return total;
}

static int gotos(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            if (i * j == 6)
                goto done;
            total++;
        }
done:
    return total;
}

static int shortcircuit(int a)
{
    int calls = 0;
    if (a > 0 && ++calls > 0)
        calls += 10;
    if (a < 0 || ++calls > 100)
        calls += 100;
    return calls;
}

int main(void)
{
    printf("dense");
    for (int i = 0; i < 10; i++)
        printf(" %d", dense(i));
    printf("\n");
    printf("sparse %d %d %d %d\n", sparse(1), sparse(1000), sparse(-5), sparse(7));
    printf("fall %d %d %d %d\n", fallthrough(1), fallthrough(2), fallthrough(3),
           fallthrough(9));
    printf("loops %d\n", loops(5));
    printf("gotos %d\n", gotos(5));
    printf("sc %d %d\n", shortcircuit(1), shortcircuit(-1));
    int tern = 5 > 3 ? 10 : 20;
    printf("tern %d %d\n", tern, 5 < 3 ? 10 : 20);
    return 0;
}
