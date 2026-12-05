/* Floating point arithmetic, conversions and comparisons. */
#include <stdio.h>
#include <float.h>

static double dmul(double a, double b) { return a * b; }
static float fadd(float a, float b) { return a + b; }
static double from_int(int x) { return (double)x; }
static float from_unsigned(unsigned x) { return (float)x; }
static int to_int(double x) { return (int)x; }
static unsigned to_unsigned(double x) { return (unsigned)x; }
static double negate(double x) { return -x; }

int main(void)
{
    double d1 = 2.75, d2 = -1.5;
    float f1 = 1.5f, f2 = 0.25f;
    long double ld = 4.5;
    printf("d %g %g %g %g\n", d1 + d2, d1 - d2, d1 * d2, d1 / d2);
    printf("f %g %g %g %g\n", (double)(f1 + f2), (double)(f1 - f2), (double)(f1 * f2),
           (double)(f1 / f2));
    printf("ld %g %g\n", (double)ld, (double)(ld * 2));
    printf("calls %g %g\n", dmul(2.5, 4.0), (double)fadd(1.5f, 2.25f));
    printf("conv %d %d %g %g\n", to_int(3.99), to_int(-3.99), from_int(-7),
           (double)from_unsigned(4000000000u));
    printf("uconv %u\n", to_unsigned(4294967295.0));
    printf("neg %g %g\n", negate(2.5), (double)-f1);
    printf("cmp %d %d %d %d\n", d1 > d2, d1 == 2.75, f1 < f2, d2 <= -1.5);
    double zero = 0.0;
    printf("nan %d %d\n", (zero / zero) != (zero / zero), (zero / zero) == (zero / zero));
    printf("limits %g %g %d %g %g %d\n", DBL_MAX, DBL_MIN, DBL_DIG, (double)FLT_MAX,
           (double)FLT_MIN, FLT_DIG);
    printf("mixed %g %g\n", f1 + d1, (double)(3 + f1));
    return 0;
}
