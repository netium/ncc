#include "testlib/helpers.h"

#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "testlib/test.h"
#include "util/strbuf.h"

#ifndef NCC_SRC_ROOT
#define NCC_SRC_ROOT "."
#endif
#ifndef NCC_BIN
#define NCC_BIN "build/ncc"
#endif
#ifndef NCC_INCLUDE_DIR
#define NCC_INCLUDE_DIR "include"
#endif

#define MAX_TMPDIRS 64

static char *g_tmpdirs[MAX_TMPDIRS];
static int   g_ntmpdirs;
static int   g_tmp_counter;

const char *test_src_root(void)
{
    return NCC_SRC_ROOT;
}

const char *test_ncc_bin(void)
{
    return NCC_BIN;
}

const char *test_include_dir(void)
{
    return NCC_INCLUDE_DIR;
}

char *test_src_path(Arena *arena, const char *rel)
{
    return test_path_join(arena, NCC_SRC_ROOT, rel);
}

char *test_path_join(Arena *arena, const char *a, const char *b)
{
    size_t la = strlen(a);
    if (la == 0)
        return arena_strdup(arena, b);
    if (a[la - 1] == '/')
        return arena_printf(arena, "%s%s", a, b);
    return arena_printf(arena, "%s/%s", a, b);
}

char *test_read_file(Arena *arena, const char *path, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    size_t cap = 4096, n = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    for (;;) {
        if (n == cap) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                fclose(fp);
                return NULL;
            }
            buf = nb;
        }
        size_t r = fread(buf + n, 1, cap - n, fp);
        n += r;
        if (r == 0)
            break;
    }
    fclose(fp);
    char *res = arena_strndup(arena, buf, n);
    free(buf);
    if (len)
        *len = n;
    return res;
}

bool test_write_file(const char *path, const char *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return false;
    bool ok = len == 0 || fwrite(data, 1, len, fp) == len;
    if (fclose(fp) != 0)
        ok = false;
    return ok;
}

bool test_write_text(const char *path, const char *text)
{
    return test_write_file(path, text, strlen(text));
}

bool test_mkdir(const char *path)
{
    return mkdir(path, 0755) == 0;
}

bool test_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static void rm_rf(const char *path)
{
    DIR *d = opendir(path);
    if (!d) {
        unlink(path);
        return;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        size_t n = strlen(path) + strlen(e->d_name) + 2;
        char *p = (char *)malloc(n);
        if (!p)
            continue;
        snprintf(p, n, "%s/%s", path, e->d_name);
        struct stat st;
        if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode))
            rm_rf(p);
        else
            unlink(p);
        free(p);
    }
    closedir(d);
    rmdir(path);
}

static void mkdir_p(const char *path)
{
    char *copy = (char *)malloc(strlen(path) + 1);
    if (!copy)
        return;
    strcpy(copy, path);
    for (char *p = copy + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(copy, 0755);
            *p = '/';
        }
    }
    mkdir(copy, 0755);
    free(copy);
}

char *test_tmpdir(Arena *arena)
{
    const char *base = getenv("NCC_TEST_TMP");
    char *root;
    if (base && *base) {
        root = arena_strdup(arena, base);
    } else {
        root = arena_printf(arena, "%s/build/test-tmp", NCC_SRC_ROOT);
    }
    mkdir_p(root);
    char *dir = arena_printf(arena, "%s/t%d-%d", root, (int)getpid(), g_tmp_counter++);
    rm_rf(dir);
    if (mkdir(dir, 0755) != 0)
        return NULL;
    if (g_ntmpdirs < MAX_TMPDIRS) {
        /* The path outlives the caller's arena, so keep a private copy. */
        size_t n = strlen(dir) + 1;
        char *copy = (char *)malloc(n);
        if (copy) {
            memcpy(copy, dir, n);
            g_tmpdirs[g_ntmpdirs++] = copy;
        }
    }
    return dir;
}

void test_cleanup_tmpdirs(void)
{
    bool keep = getenv("NCC_TEST_KEEP") != NULL;
    for (int i = 0; i < g_ntmpdirs; i++) {
        if (!keep)
            rm_rf(g_tmpdirs[i]);
        free(g_tmpdirs[i]);
    }
    g_ntmpdirs = 0;
}

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void read_fd(int fd, StrBuf *sb)
{
    char buf[4096];
    for (;;) {
        ssize_t r = read(fd, buf, sizeof buf);
        if (r > 0) {
            sb_write(sb, buf, (size_t)r);
            continue;
        }
        if (r < 0 && errno == EINTR)
            continue;
        break;
    }
}

bool proc_run(Arena *arena, char *const argv[], const char *cwd, int timeout_ms,
              ProcResult *res)
{
    memset(res, 0, sizeof *res);
    res->exit_code = -1;

    int outp[2], errp[2];
    if (pipe(outp) != 0)
        return false;
    if (pipe(errp) != 0) {
        close(outp[0]);
        close(outp[1]);
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(outp[0]);
        close(outp[1]);
        close(errp[0]);
        close(errp[1]);
        return false;
    }
    if (pid == 0) {
        dup2(outp[1], STDOUT_FILENO);
        dup2(errp[1], STDERR_FILENO);
        close(outp[0]);
        close(outp[1]);
        close(errp[0]);
        close(errp[1]);
        if (cwd && chdir(cwd) != 0)
            _exit(127);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(outp[1]);
    close(errp[1]);

    StrBuf so, se;
    sb_init(&so, arena);
    sb_init(&se, arena);

    long long deadline = now_ms() + timeout_ms;
    struct pollfd fds[2];
    fds[0].fd = outp[0];
    fds[0].events = POLLIN;
    fds[1].fd = errp[0];
    fds[1].events = POLLIN;
    int open_fds = 2;
    while (open_fds > 0) {
        long long remaining = deadline - now_ms();
        if (remaining <= 0) {
            res->timed_out = true;
            kill(pid, SIGKILL);
            break;
        }
        int r = poll(fds, 2, (int)remaining);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        for (int i = 0; i < 2; i++) {
            if (fds[i].fd < 0 || fds[i].revents == 0)
                continue;
            char buf[4096];
            ssize_t n = read(fds[i].fd, buf, sizeof buf);
            if (n > 0) {
                sb_write(i == 0 ? &so : &se, buf, (size_t)n);
            } else if (n == 0 || (n < 0 && errno != EINTR)) {
                close(fds[i].fd);
                fds[i].fd = -1;
                open_fds--;
            }
        }
    }
    if (res->timed_out) {
        /* Drain whatever is left so the child can exit. */
        if (fds[0].fd >= 0)
            read_fd(fds[0].fd, &so);
        if (fds[1].fd >= 0)
            read_fd(fds[1].fd, &se);
    }
    if (fds[0].fd >= 0)
        close(fds[0].fd);
    if (fds[1].fd >= 0)
        close(fds[1].fd);

    int status = 0;
    for (;;) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid)
            break;
        if (w < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (now_ms() >= deadline) {
            res->timed_out = true;
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            break;
        }
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 1000000;
        nanosleep(&ts, NULL);
    }
    if (WIFEXITED(status)) {
        res->exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        res->term_signal = WTERMSIG(status);
    }

    res->out_len = so.len;
    res->err_len = se.len;
    res->out = arena_strndup(arena, so.data ? so.data : "", so.len);
    res->err = arena_strndup(arena, se.data ? se.data : "", se.len);
    return true;
}

static const char *line_at(const char *s, size_t len, size_t pos, size_t *llen)
{
    size_t start = pos;
    while (start > 0 && s[start - 1] != '\n')
        start--;
    size_t end = pos;
    while (end < len && s[end] != '\n')
        end++;
    *llen = end - start;
    return s + start;
}

bool test_golden(Arena *arena, const char *path, const char *actual, size_t len)
{
    if (getenv("NCC_TEST_UPDATE_GOLDEN")) {
        char *copy = (char *)malloc(strlen(path) + 1);
        if (copy) {
            strcpy(copy, path);
            char *slash = strrchr(copy, '/');
            if (slash) {
                *slash = '\0';
                mkdir_p(copy);
            }
            free(copy);
        }
        if (!test_write_file(path, actual, len)) {
            test_fail(__FILE__, __LINE__, "cannot write golden file %s", path);
            return false;
        }
        printf("    (updated golden %s)\n", path);
        return true;
    }
    size_t elen = 0;
    char *exp = test_read_file(arena, path, &elen);
    if (!exp) {
        test_fail(__FILE__, __LINE__,
                  "golden file missing: %s (run with NCC_TEST_UPDATE_GOLDEN=1 to create it)",
                  path);
        return false;
    }
    if (elen == len && memcmp(exp, actual, len) == 0)
        return true;

    size_t i = 0;
    while (i < len && i < elen && exp[i] == actual[i])
        i++;
    size_t line = 1;
    for (size_t k = 0; k < i; k++)
        if (exp[k] == '\n')
            line++;
    size_t alen = 0, blen = 0;
    const char *aline = i < len ? line_at(actual, len, i, &alen) : "";
    const char *bline = i < elen ? line_at(exp, elen, i, &blen) : "";
    test_fail(__FILE__, __LINE__,
              "golden mismatch in %s at line %zu, byte %zu\n      actual:   %.*s\n      expected: %.*s",
              path, line, i, (int)alen, aline, (int)blen, bline);
    return false;
}
