/* The bundled hosted headers and the C library. */
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <iso646.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

int main(void)
{
    int values[6] = { 5, 3, 9, 1, 7, 2 };
    qsort(values, 6, sizeof(int), cmp_int);
    printf("qsort");
    for (int i = 0; i < 6; i++)
        printf(" %d", values[i]);
    printf("\n");

    char buf[64];
    snprintf(buf, sizeof buf, "%d|%s|%c|%.3f|%x|%ld", 42, "str", 'q', 2.5, 255, 1234567L);
    printf("snprintf %s\n", buf);

    char dst[16];
    strcpy(dst, "copy");
    strcat(dst, "cat");
    printf("string %s %zu %d\n", dst, strlen(dst), strcmp("abc", "abd") < 0);
    memset(dst, 'x', 3);
    memcpy(dst, "abcd", 4);
    printf("mem %s %d\n", dst, memcmp("abc", "abd", 3) < 0);
    const char *found = strchr("hello world", 'w');
    printf("strchr %s\n", found ? found : "(null)");

    printf("ctype %d %d %d %d\n", isdigit('7') != 0, isalpha('x') != 0, isspace(' ') != 0,
           toupper('a'));
    printf("stdlib %d %ld %d\n", atoi("123"), atol("456789"), abs(-7));
    printf("math %g %g %g\n", sqrt(16.0), pow(2.0, 10.0), fabs(-2.5));
    printf("inttypes %" PRId64 " %" PRIu32 "\n", (int64_t)-1234567890123LL,
           (uint32_t)4000000000u);
    printf("stdint %d %ld %llu\n", (int)INT8_MAX, (long)INT64_MIN, (unsigned long long)UINT64_MAX);
    printf("bool %d %d\n", (int)true, (int)false);
    printf("iso %d %d\n", 1 and 1, not 0);
    printf("offsetof %zu %zu\n", offsetof(struct { int a; double b; }, b), sizeof(size_t));
    errno = 0;
    printf("errno %d\n", errno);
    assert(1 + 1 == 2);
    void *mem = calloc(4, sizeof(int));
    printf("calloc %d\n", mem != NULL);
    free(mem);
    return 0;
}
