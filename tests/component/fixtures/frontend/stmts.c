/* Statements. */
int g;

int control(int n)
{
    int total = 0;
    if (n > 0)
        total = 1;
    else if (n < 0)
        total = -1;
    else
        total = 0;

    while (n > 0) {
        n--;
        total += n;
    }

    do {
        total++;
    } while (total < 10);

    for (int i = 0; i < 5; i++) {
        if (i == 3)
            continue;
        total += i;
    }

    for (;;) {
        if (total > 100)
            break;
        total += 2;
    }

    return total;
}

int switches(int n)
{
    int r = 0;
    switch (n) {
    case 0:
        r = 1;
        break;
    case 1:
    case 2:
        r = 2;
        break;
    case 10:
        r = 3;
        /* fall through */
    default:
        r += 4;
        break;
    }
    switch (n) {
    default:
        r++;
        break;
    case 100:
        r += 2;
        break;
    }
    return r;
}

int labels(int n)
{
    int r = 0;
    if (n > 0)
        goto positive;
    r = -1;
    goto done;
positive:
    r = 1;
done:
    return r;
}

void blocks(void)
{
    int x = 1;
    {
        int x = 2;
        {
            int x = 3;
            g += x;
        }
        g += x;
    }
    g += x;
    ;
}

int mixed(void)
{
    int a = 1;
    a++;
    int b = a + 1;
    for (int i = 0; i < 3; i++) {
        int c = i;
        b += c;
    }
    return b;
}

int returns(int n)
{
    if (n)
        return 1;
    return 0;
}

void void_returns(int n)
{
    if (n)
        return;
    g = n;
}
