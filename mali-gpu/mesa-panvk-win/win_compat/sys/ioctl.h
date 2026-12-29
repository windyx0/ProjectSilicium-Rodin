#ifndef _WIN_COMPAT_SYS_IOCTL_H_
#define _WIN_COMPAT_SYS_IOCTL_H_
#include <linux/ioctl.h>
#include <errno.h>
static inline int ioctl(int fd, unsigned long request, ...) {
   (void)fd;
   (void)request;
   errno = ENOSYS;
   return -1;
}
#endif
