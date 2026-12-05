/* Pointers, arrays, function pointers and a linked list. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Node {
    int value;
    struct Node *next;
};

static struct Node *push(struct Node *head, int v)
{
    struct Node *n = (struct Node *)malloc(sizeof(struct Node));
    n->value = v;
    n->next = head;
    return n;
}

static int list_sum(struct Node *h)
{
    int s = 0;
    for (; h; h = h->next)
        s += h->value;
    return s;
}

static int mul(int a, int b) { return a * b; }
static int sub(int a, int b) { return a - b; }
static int apply(int (*fn)(int, int), int a, int b) { return fn(a, b); }

int main(void)
{
    int arr[10];
    for (int i = 0; i < 10; i++)
        arr[i] = i * i;
    int *q = arr + 3;
    printf("ptr %d %d %d %ld\n", *q, q[-1], q[2], (long)(q - arr));

    int m[3][4];
    for (int a = 0; a < 3; a++)
        for (int b = 0; b < 4; b++)
            m[a][b] = a * 10 + b;
    printf("m %d %d %d\n", m[0][0], m[1][2], m[2][3]);
    int (*row)[4] = m;
    printf("row %d %d\n", row[0][3], (*(row + 2))[1]);

    int *dyn = (int *)malloc(8 * sizeof(int));
    for (int i = 0; i < 8; i++)
        dyn[i] = 8 - i;
    int total = 0;
    for (int i = 0; i < 8; i++)
        total += dyn[i];
    printf("dyn %d %d\n", total, dyn[3]);
    free(dyn);

    struct Node *head = NULL;
    for (int i = 1; i <= 5; i++)
        head = push(head, i * 3);
    printf("list %d\n", list_sum(head));
    while (head) {
        struct Node *next = head->next;
        free(head);
        head = next;
    }

    int (*table[2])(int, int) = { mul, sub };
    printf("fp %d %d %d\n", apply(mul, 6, 7), table[0](4, 5), table[1](9, 2));

    char buf[16] = "hello";
    char *p = buf;
    int len = 0;
    while (*p++)
        len++;
    printf("str %s %d %zu %c\n", buf, len, strlen(buf), buf[1]);
    void *vp = arr;
    printf("void %d\n", *(int *)vp);
    return 0;
}
