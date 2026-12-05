/* Variadic functions with mixed argument types. */
#include <stdio.h>
#include <stdarg.h>

static int vsum(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    int total = 0;
    for (int i = 0; i < n; i++)
        total += va_arg(ap, int);
    va_end(ap);
    return total;
}

static double vdsum(int n, ...)
{
    va_list ap, copy;
    va_start(ap, n);
    va_copy(copy, ap);
    double total = 0;
    for (int i = 0; i < n; i++)
        total += va_arg(ap, double);
    double again = 0;
    for (int i = 0; i < n; i++)
        again += va_arg(copy, double);
    va_end(copy);
    va_end(ap);
    return total + again;
}

static long vmixed(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    long total = 0;
    for (int i = 0; i < n; i++) {
        int kind = va_arg(ap, int);
        if (kind == 0)
            total += va_arg(ap, int);
        else if (kind == 1)
            total += (long)va_arg(ap, double);
        else
            total += (long)(size_t)va_arg(ap, void *);
    }
    va_end(ap);
    return total;
}

static void forward(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

int main(void)
{
    printf("vsum %d %d\n", vsum(3, 10, 20, 30), vsum(8, 1, 2, 3, 4, 5, 6, 7, 8));
    printf("vdsum %g\n", vdsum(3, 1.5, 2.5, 3.5));
    printf("vmixed %ld\n", vmixed(3, 0, 10, 1, 2.5, 2, (void *)0));
    forward("forward %d %s %g\n", 7, "ok", 0.5);
    return 0;
}
