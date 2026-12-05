/* Test helpers: subprocesses, scratch files, golden comparison. */
#ifndef NCC_TESTLIB_HELPERS_H
#define NCC_TESTLIB_HELPERS_H

#include <stdbool.h>
#include <stddef.h>

#include "util/arena.h"

typedef struct ProcResult {
    int    exit_code;   /* -1 when the process did not exit normally */
    int    term_signal; /* 0 when none */
    bool   timed_out;
    char  *out;         /* NUL-terminated, owned by the caller's arena */
    char  *err;
    size_t out_len;
    size_t err_len;
} ProcResult;

/* Runs argv[0] with the given arguments, capturing stdout and stderr.
   cwd may be NULL. Returns false when the process could not be started. */
bool proc_run(Arena *arena, char *const argv[], const char *cwd, int timeout_ms,
              ProcResult *res);

char *test_read_file(Arena *arena, const char *path, size_t *len);
bool  test_write_file(const char *path, const char *data, size_t len);
bool  test_write_text(const char *path, const char *text);
bool  test_mkdir(const char *path);
bool  test_file_exists(const char *path);
char *test_path_join(Arena *arena, const char *a, const char *b);

/* Creates and returns a fresh scratch directory for the current test.
   Removed automatically when the test ends unless NCC_TEST_KEEP is set. */
char *test_tmpdir(Arena *arena);

/* Removes every scratch directory created by the current test. */
void test_cleanup_tmpdirs(void);

/* Compares actual against the golden file at path. With
   NCC_TEST_UPDATE_GOLDEN set, rewrites the golden file instead. */
bool test_golden(Arena *arena, const char *path, const char *actual, size_t len);

const char *test_src_root(void);
const char *test_ncc_bin(void);
const char *test_include_dir(void);

/* Path of a file below the source tree, or below the source tree's tests
   directory when rel starts with "tests/". */
char *test_src_path(Arena *arena, const char *rel);

#endif /* NCC_TESTLIB_HELPERS_H */
