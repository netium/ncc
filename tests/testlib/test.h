/* Minimal test framework: registration, assertions, runner. */
#ifndef NCC_TESTLIB_TEST_H
#define NCC_TESTLIB_TEST_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct TestCase {
    const char *suite;
    const char *name;
    void      (*fn)(void);
    const char *file;
    int         line;
} TestCase;

typedef struct TestRegistry {
    TestCase *cases;
    size_t    len;
    size_t    cap;
} TestRegistry;

void test_register(TestRegistry *r, const char *suite, const char *name,
                   void (*fn)(void), const char *file, int line);

/* Runs every registered test whose "suite.name" matches all --filter
   substrings. Options: --list, --verbose, --filter <substr>.
   Returns 0 when nothing failed. */
int test_run_all(int argc, char **argv, const char *label,
                 void (*register_all)(TestRegistry *));

/* Each test file defines its tests with TEST and registers them in one
   register_<module>_tests function with TEST_ADD. */
#define TEST(suite, name) static void test_##suite##_##name(void)
#define TEST_ADD(r, suite, name) \
    test_register((r), #suite, #name, test_##suite##_##name, __FILE__, __LINE__)

void test_fail(const char *file, int line, const char *fmt, ...);
void test_skip(const char *reason);

#define CHECK(cond) \
    do { \
        if (!(cond)) \
            test_fail(__FILE__, __LINE__, "CHECK failed: %s", #cond); \
    } while (0)

#define CHECK_MSG(cond, ...) \
    do { \
        if (!(cond)) \
            test_fail(__FILE__, __LINE__, __VA_ARGS__); \
    } while (0)

#define CHECK_EQ(a, b) \
    do { \
        long long _a = (long long)(a), _b = (long long)(b); \
        if (_a != _b) \
            test_fail(__FILE__, __LINE__, \
                      "CHECK_EQ failed: %s == %s (%lld vs %lld)", #a, #b, _a, _b); \
    } while (0)

#define CHECK_UEQ(a, b) \
    do { \
        unsigned long long _a = (unsigned long long)(a), _b = (unsigned long long)(b); \
        if (_a != _b) \
            test_fail(__FILE__, __LINE__, \
                      "CHECK_UEQ failed: %s == %s (%llu vs %llu)", #a, #b, _a, _b); \
    } while (0)

#define CHECK_STR_EQ(a, b) \
    do { \
        const char *_a = (a), *_b = (b); \
        if (strcmp(_a, _b) != 0) \
            test_fail(__FILE__, __LINE__, \
                      "CHECK_STR_EQ failed: %s == %s\n      actual:   \"%s\"\n      expected: \"%s\"", \
                      #a, #b, _a, _b); \
    } while (0)

#define CHECK_MEM_EQ(a, b, n) \
    do { \
        const void *_a = (a), *_b = (b); \
        size_t _n = (size_t)(n); \
        if (memcmp(_a, _b, _n) != 0) \
            test_fail(__FILE__, __LINE__, "CHECK_MEM_EQ failed: %s == %s (%zu bytes)", \
                      #a, #b, _n); \
    } while (0)

#define REQUIRE(cond) \
    do { \
        if (!(cond)) { \
            test_fail(__FILE__, __LINE__, "REQUIRE failed: %s", #cond); \
            return; \
        } \
    } while (0)

#define SKIP(reason) \
    do { \
        test_skip(reason); \
        return; \
    } while (0)

#endif /* NCC_TESTLIB_TEST_H */
