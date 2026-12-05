/* Variable length arrays. */
#include <stdio.h>

static int sum_vla(int n, int a[n])
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}

static int sum_2d(int rows, int cols, int a[rows][cols])
{
    int s = 0;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            s += a[i][j];
    return s;
}

int main(void)
{
    int n = 5;
    int v[n];
    for (int i = 0; i < n; i++)
        v[i] = i + 1;
    printf("vla %d %zu\n", sum_vla(n, v), sizeof v);

    int rows = 3, cols = 2;
    int grid[rows][cols];
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            grid[i][j] = i * 10 + j;
    printf("vla2d %d %zu %d\n", sum_2d(rows, cols, grid), sizeof grid, grid[2][1]);

    for (int size = 1; size <= 4; size++) {
        int loop[size];
        for (int i = 0; i < size; i++)
            loop[i] = size - i;
        printf("loop %d %d\n", size, sum_vla(size, loop));
    }
    return 0;
}
