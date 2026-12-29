#ifndef _WIN_COMPAT_POLL_H_
#define _WIN_COMPAT_POLL_H_

#ifdef __cplusplus
extern "C" {
#endif

#define POLLIN   0x0001
#define POLLPRI  0x0002
#define POLLOUT  0x0004
#define POLLERR  0x0008
#define POLLHUP  0x0010
#define POLLNVAL 0x0020

typedef unsigned long nfds_t;

struct pollfd {
   int fd;
   short events;
   short revents;
};

static inline int poll(struct pollfd *fds, nfds_t nfds, int timeout) {
   (void)fds;
   (void)nfds;
   (void)timeout;
   return 0;
}

#ifdef __cplusplus
}
#endif

#endif
