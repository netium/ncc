#include "testlib/test.h"

#include <stdio.h>
#include <stdlib.h>

#include "testlib/helpers.h"

#define MAX_FILTERS 16

static int         g_failures;
static const char *g_skip_reason;

void test_register(TestRegistry *r, const char *suite, const char *name,
                   void (*fn)(void), const char *file, int line)
{
    if (r->len == r->cap) {
        r->cap = r->cap ? r->cap * 2 : 64;
        r->cases = (TestCase *)realloc(r->cases, r->cap * sizeof(TestCase));
        if (!r->cases) {
            fprintf(stderr, "test registry: out of memory\n");
            exit(2);
        }
    }
    TestCase *c = &r->cases[r->len++];
    c->suite = suite;
    c->name = name;
    c->fn = fn;
    c->file = file;
    c->line = line;
}

void test_fail(const char *file, int line, const char *fmt, ...)
{
    g_failures++;
    printf("    %s:%d: ", file, line);
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

void test_skip(const char *reason)
{
    g_skip_reason = reason;
}

static int cmp_case(const void *pa, const void *pb)
{
    const TestCase *a = (const TestCase *)pa;
    const TestCase *b = (const TestCase *)pb;
    int c = strcmp(a->suite, b->suite);
    if (c != 0)
        return c;
    return strcmp(a->name, b->name);
}

static bool case_selected(const TestCase *c, char *const *filters, int nf)
{
    char full[256];
    snprintf(full, sizeof full, "%s.%s", c->suite, c->name);
    for (int i = 0; i < nf; i++)
        if (!strstr(full, filters[i]))
            return false;
    return true;
}

int test_run_all(int argc, char **argv, const char *label,
                 void (*register_all)(TestRegistry *))
{
    TestRegistry reg;
    reg.cases = NULL;
    reg.len = 0;
    reg.cap = 0;
    register_all(&reg);
    qsort(reg.cases, reg.len, sizeof(TestCase), cmp_case);

    bool list = false, verbose = false;
    const char *filters[MAX_FILTERS];
    int nf = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--list") == 0) {
            list = true;
        } else if (strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "--filter") == 0 && i + 1 < argc) {
            if (nf < MAX_FILTERS)
                filters[nf++] = argv[++i];
            else
                i++;
        } else {
            fprintf(stderr, "usage: %s [--list] [--verbose] [--filter substr]...\n",
                    argv[0]);
            free(reg.cases);
            return 2;
        }
    }

    size_t run = 0, passed = 0, failed = 0, skipped = 0;
    for (size_t i = 0; i < reg.len; i++) {
        TestCase *c = &reg.cases[i];
        if (!case_selected(c, (char *const *)filters, nf))
            continue;
        if (list) {
            printf("%s.%s\n", c->suite, c->name);
            continue;
        }
        run++;
        if (verbose)
            printf("[ RUN  ] %s.%s (%s:%d)\n", c->suite, c->name, c->file, c->line);
        else
            printf("[ RUN  ] %s.%s\n", c->suite, c->name);
        fflush(stdout);
        g_failures = 0;
        g_skip_reason = NULL;
        c->fn();
        test_cleanup_tmpdirs();
        if (g_skip_reason) {
            printf("[ SKIP ] %s.%s (%s)\n", c->suite, c->name, g_skip_reason);
            skipped++;
        } else if (g_failures) {
            printf("[ FAIL ] %s.%s (%d check%s failed)\n", c->suite, c->name,
                   g_failures, g_failures == 1 ? "" : "s");
            failed++;
        } else {
            printf("[  OK  ] %s.%s\n", c->suite, c->name);
            passed++;
        }
        fflush(stdout);
    }

    if (!list)
        printf("\n%s: %zu run, %zu passed, %zu failed, %zu skipped\n", label, run,
               passed, failed, skipped);
    free(reg.cases);
    return failed ? 1 : 0;
}
