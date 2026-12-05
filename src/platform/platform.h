/* Thin wrappers over the few non-C99 facilities the compiler needs. The
   prototypes are repeated here so that this file needs no system headers. */
#ifndef NCC_PLATFORM_PLATFORM_H
#define NCC_PLATFORM_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>

/* Runs argv[0] with the given arguments and waits for it. Returns the exit
   status, or -1 when the program could not be started or was killed. */
int plat_run(char *const argv[]);

/* Copies the directory containing the running executable, with a trailing
   slash, into buf. Returns false when it cannot be determined. */
bool plat_exe_dir(char *buf, size_t buflen);

bool plat_file_exists(const char *path);
int  plat_getpid(void);

/* Installs fn as the handler for interrupt (2) and termination (15) signals. */
void plat_on_signal(void (*fn)(int));

#endif /* NCC_PLATFORM_PLATFORM_H */
