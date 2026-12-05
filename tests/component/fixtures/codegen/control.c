/* Loops, switch, goto and short-circuit evaluation. */
int dense_switch(int x)
{
    switch (x) {
    case 0:
    case 1:
    case 2:
        return 1;
    case 3:
    case 4:
    case 5:
        return 2;
    case 6:
    case 7:
        return 3;
    default:
        return 0;
    }
}

int sparse_switch(int x)
{
    switch (x) {
    case 1:
        return 10;
    case 1000:
        return 20;
    case -5:
        return 30;
    default:
        return 40;
    }
}

int fallthrough(int x)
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

int loops(int n)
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

int gotos(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            if (i * j == 6)
                goto done;
            total += 1;
        }
    }
done:
    return total;
}

int shortcircuit(int a)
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
    int failures = 0;
    for (int i = 0; i < 10; i++) {
        int expected = i <= 2 ? 1 : (i <= 5 ? 2 : (i <= 7 ? 3 : 0));
        if (dense_switch(i) != expected)
            failures++;
    }
    if (sparse_switch(1) != 10 || sparse_switch(1000) != 20 || sparse_switch(-5) != 30 ||
        sparse_switch(7) != 40)
        failures++;
    if (fallthrough(1) != 3 || fallthrough(2) != 2 || fallthrough(3) != 4 ||
        fallthrough(9) != 0)
        failures++;
    if (loops(5) != (0 + 1 + 3) + 30 + 200)
        failures++;
    /* the loop stops at i == 2, j == 3, after 13 pairs */
    if (gotos(5) != 13)
        failures++;
    if (shortcircuit(1) != 12 || shortcircuit(-1) != 100)
        failures++;
    return failures;
}
