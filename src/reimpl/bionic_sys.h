#ifndef NG_BIONIC_SYS_H
#define NG_BIONIC_SYS_H

#include <stdarg.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>
#include <sys/time.h>

#ifdef __cplusplus
extern "C" {
#endif

int bionic_android_log_write(int prio, const char *tag, const char *text);
int bionic_android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap);
int bionic_android_log_print(int prio, const char *tag, const char *fmt, ...);

int bionic_clock_gettime(int clock_id, struct timespec *tp);
int bionic_gettimeofday(struct timeval *tv, void *tz);
int bionic_nanosleep(const struct timespec *req, struct timespec *rem);
int bionic_usleep(unsigned int usec);
int bionic_sched_yield(void);

long          bionic_sysconf(int name);
unsigned long bionic_getauxval(unsigned long type);
int           bionic_getpid(void);
int           bionic_getuid(void);
int           bionic_geteuid(void);
int           bionic_getgid(void);
int           bionic_getegid(void);
unsigned int  bionic_alarm(unsigned int seconds);
mode_t        bionic_umask(mode_t mask);
int           bionic_system(const char *cmd);
long          bionic_syscall(long number, ...);
int           bionic_sigaction(int signum, const void *act, void *oldact);
void         *bionic_bsd_signal(int signum, void *handler);
int           bionic_raise(int sig);
int           bionic_kill(int pid, int sig);

void       *bionic_dlopen(const char *filename, int flags);
void       *bionic_dlsym(void *handle, const char *symbol);
int         bionic_dlclose(void *handle);
const char *bionic_dlerror(void);

void  bionic_stack_chk_fail(void);
void  bionic_abort(void);
void  bionic_exit(int status);
int   bionic_cxa_atexit(void (*func)(void *), void *arg, void *dso_handle);
void  bionic_cxa_finalize(void *dso_handle);
void *bionic_gnu_Unwind_Find_exidx(void *pc, int *pcount);

extern uintptr_t bionic_stack_chk_guard;

#ifdef __cplusplus
}
#endif

#endif /* NG_BIONIC_SYS_H */
