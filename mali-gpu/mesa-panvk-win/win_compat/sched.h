#ifndef _WIN_COMPAT_SCHED_H_
#define _WIN_COMPAT_SCHED_H_

#ifdef __MINGW32__
#include_next <sched.h>
#else

#ifdef __cplusplus
extern "C" {
#endif

__declspec(dllimport) int __stdcall SwitchToThread(void);

static inline int sched_yield(void) {
   SwitchToThread();
   return 0;
}

#ifdef __cplusplus
}
#endif

#endif

#endif
