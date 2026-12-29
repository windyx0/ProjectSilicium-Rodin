#ifndef _WIN_COMPAT_UNISTD_H_
#define _WIN_COMPAT_UNISTD_H_

#ifdef __MINGW32__
#include_next <unistd.h>
#endif

#include <io.h>
#include <process.h>
#include <stdint.h>
#include <stddef.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WIN_PANTHOR_FD_BASE 0x4000
#define WIN_PANTHOR_DEV_PATH "\\\\.\\MT6899GPU"

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#ifndef O_RDWR
#define O_RDWR 2
#endif

#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
typedef ptrdiff_t ssize_t;
#endif

static inline int getpagesize(void) {
   return 4096;
}

int win_panthor_open(const char *path, int flags, ...);
int win_panthor_close(int fd);
int win_panthor_dup(int fd);
int win_panthor_stat(const char *path, struct stat *st);
int win_panthor_is_fd(int fd);

#ifdef __cplusplus
}
#endif

#endif
