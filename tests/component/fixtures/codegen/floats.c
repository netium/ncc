/* Floating point arithmetic, conversions and comparisons. */
double dmul(double a, double b) { return a * b; }
float fadd(float a, float b) { return a + b; }
double from_int(int x) { return (double)x; }
float from_unsigned(unsigned x) { return (float)x; }
int to_int(double x) { return (int)x; }
unsigned to_unsigned(double x) { return (unsigned)x; }
double negate(double x) { return -x; }
int less(double a, double b) { return a < b; }
int equal(double a, double b) { return a == b; }
double accumulate(int n)
{
    double total = 0.0;
    for (int i = 0; i < n; i++)
        total += (double)i * 0.5;
    return total;
}
float mixed(float f, double d, int i) { return f + (float)d + (float)i; }

int main(void)
{
    int failures = 0;
    if (dmul(2.5, 4.0) != 10.0)
        failures++;
    if (fadd(1.5f, 2.25f) != 3.75f)
        failures++;
    if (from_int(-7) != -7.0)
        failures++;
    if (from_unsigned(4000000000u) != 4000000000.0f)
        failures++;
    if (to_int(3.99) != 3 || to_int(-3.99) != -3)
        failures++;
    if (to_unsigned(4294967295.0) != 4294967295u)
        failures++;
    if (negate(2.5) != -2.5)
        failures++;
    if (!less(1.0, 2.0) || less(2.0, 1.0))
        failures++;
    if (!equal(1.5, 1.5) || equal(1.5, 2.5))
        failures++;
    if (accumulate(4) != 0.0 + 0.5 + 1.0 + 1.5)
        failures++;
    if (mixed(1.0f, 2.0, 3) != 6.0f)
        failures++;
    double zero = 0.0;
    if ((zero / zero) == (zero / zero))
        failures++;
    return failures;
}
