#ifndef _WIN_COMPAT_SYS_SYSMACROS_H_
#define _WIN_COMPAT_SYS_SYSMACROS_H_

#include <stdint.h>

static inline unsigned int major(uint64_t dev) {
   return (unsigned int)((dev >> 8) & 0xfffU);
}

static inline unsigned int minor(uint64_t dev) {
   return (unsigned int)(dev & 0xffU);
}

static inline uint64_t makedev(unsigned int maj, unsigned int min) {
   return (((uint64_t)(maj & 0xfffU)) << 8) | (uint64_t)(min & 0xffU);
}

#endif
