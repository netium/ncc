#include "platform/platform.h"

#include <stdio.h>
#include <string.h>

/* posix_spawnp searches PATH, like execvp. */
extern int   posix_spawnp(int *pid, const char *file, const void *file_actions,
                          const void *attrp, char *const argv[], char *const envp[]);
extern int   waitpid(int pid, int *status, int options);
extern int   getpid(void);
extern char **environ;
extern void  (*signal(int sig, void (*handler)(int)))(int);

#define PLAT_SIGINT  2
#define PLAT_SIGTERM 15

#if defined(__APPLE__)
extern int _NSGetExecutablePath(char *buf, unsigned int *size);
#else
extern long readlink(const char *path, char *buf, unsigned long bufsiz);
#endif

int plat_run(char *const argv[])
{
    int pid = 0;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0)
        return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
        ; /* retry on EINTR */
    if ((status & 0x7f) == 0)
        return (status >> 8) & 0xff;
    return -1;
}

bool plat_exe_dir(char *buf, size_t buflen)
{
    char path[4096];
    size_t n = 0;
#if defined(__APPLE__)
    unsigned int size = (unsigned int)sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0)
        return false;
    n = strlen(path);
#else
    long r = readlink("/proc/self/exe", path, sizeof path - 1);
    if (r <= 0)
        return false;
    path[r] = '\0';
    n = (size_t)r;
#endif
    while (n > 0 && path[n - 1] != '/')
        n--;
    if (n == 0 || n >= buflen)
        return false;
    memcpy(buf, path, n);
    buf[n] = '\0';
    return true;
}

bool plat_file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    fclose(f);
    return true;
}

int plat_getpid(void)
{
    return getpid();
}

void plat_on_signal(void (*fn)(int))
{
    signal(PLAT_SIGINT, fn);
    signal(PLAT_SIGTERM, fn);
}
