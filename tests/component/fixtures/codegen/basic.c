/* Arithmetic, calls and control flow. */
int g_count = 3;

int add(int a, int b) { return a + b; }
long widen(int a) { return (long)a * 1000; }
unsigned udiv(unsigned a, unsigned b) { return a / b; }
int srem(int a, int b) { return a % b; }
int shifts(int a, int b) { return (a << b) + (a >> b); }

static int helper(int x) { return x * x + 1; }

int sum_to(int n)
{
    int total = 0;
    for (int i = 1; i <= n; i++)
        total += i;
    return total;
}

int classify(int x)
{
    if (x < 0)
        return -1;
    if (x == 0)
        return 0;
    return 1;
}

int call_chain(int x)
{
    return helper(add(x, 1)) + classify(x) + (int)widen(x) % 7;
}

int main(void)
{
    int failures = 0;
    if (add(2, 3) != 5)
        failures++;
    if (widen(4) != 4000)
        failures++;
    if (udiv(4000000000u, 4u) != 1000000000u)
        failures++;
    if (srem(-7, 2) != -1)
        failures++;
    if (shifts(1, 3) != 8)
        failures++;
    if (sum_to(10) != 55)
        failures++;
    if (classify(-5) != -1 || classify(0) != 0 || classify(7) != 1)
        failures++;
    if (call_chain(2) != 10 + 1 + 0 + 2000 % 7)
        failures++;
    if (g_count != 3)
        failures++;
    return failures;
}
