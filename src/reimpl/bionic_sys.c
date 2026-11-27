#include "reimpl/bionic_sys.h"
#include "reimpl/android_ndk.h"
#include "reimpl/bionic_errno.h"
#include "reimpl/bionic_io.h"
#include "reimpl/dynlib.h"
#include "reimpl/egl_shim.h"
#include "reimpl/logger.h"
#include "loader/so_util.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

uintptr_t bionic_stack_chk_guard = 0xDEADBEEFu;

static __thread const char *g_dlerror_msg = NULL;

#define DL_HANDLE_GLES     ((void *)0x1001)
#define DL_HANDLE_EGL      ((void *)0x1002)
#define DL_HANDLE_ANDROID  ((void *)0x1003)
#define DL_HANDLE_LIBC     ((void *)0x1004)
#define DL_HANDLE_OPENSLES ((void *)0x1005)

static const char *prio_str(int p) {
    switch (p) {
        case 2: return "AND-V";
        case 3: return "AND-D";
        case 4: return "AND-I";
        case 5: return "AND-W";
        case 6: return "AND-E";
        case 7: return "AND-F";
        default: return "AND";
    }
}

/* Rate-limit repeated Android log spam so SD I/O never stalls */
#define AND_LOG_BUCKETS 32
typedef struct {
    uint32_t hash;
    uint32_t count;
} AndLogRec;
static AndLogRec g_and_log_rl[AND_LOG_BUCKETS];
static uint32_t  g_and_log_rl_next = 0;

static uint32_t hash_and_msg_prefix(int prio, const char *tag, const char *text) {
    uint32_t h = 2166136261u ^ (uint32_t)prio;
    if (tag) {
        for (const char *p = tag; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    }
    if (text) {
        for (int i = 0; i < 80 && text[i] && text[i] != '\n' && text[i] != '\r'; i++) {
            h = (h ^ (uint8_t)text[i]) * 16777619u;
        }
    }
    return h ? h : 1u;
}

static void emit_android_log_rl(int prio, const char *tag, const char *text) {
    const char *t = tag ? tag : "?";
    const char *s = text ? text : "";
    uint32_t h = hash_and_msg_prefix(prio, t, s);
    uint32_t cnt = 1;
    int found = -1;
    for (int i = 0; i < AND_LOG_BUCKETS; i++) {
        if (g_and_log_rl[i].hash == h) {
            found = i;
            break;
        }
    }
    if (found >= 0) {
        cnt = ++g_and_log_rl[found].count;
    } else {
        uint32_t slot = g_and_log_rl_next++ & (AND_LOG_BUCKETS - 1u);
        g_and_log_rl[slot].hash = h;
        g_and_log_rl[slot].count = 1;
    }
    if (cnt <= 3u) {
        ng_log_printf(prio_str(prio), "[%s] %s", t, s);
    } else if ((cnt % 100u) == 0u) {
        ng_log_printf(prio_str(prio), "[%s] %s (suppressed %u repeats)", t, s, (unsigned)(cnt - 3u));
    }
}

int bionic_android_log_write(int prio, const char *tag, const char *text) {
#ifndef NG_TEST_HARNESS
    /* Release build: suppress noisy guest ANDROID_LOG_VERBOSE/DEBUG (prio <= 3) hot-path spam */
    if (prio <= 3) return 0;
#endif
    emit_android_log_rl(prio, tag, text);
    return 0;
}

int bionic_android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) {
#ifndef NG_TEST_HARNESS
    if (prio <= 3) return 0;
#endif
    char fbuf[512];
    char buf[1400];
    vsnprintf(buf, sizeof(buf), bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
    emit_android_log_rl(prio, tag, buf);
    return 0;
}

int bionic_android_log_print(int prio, const char *tag, const char *fmt, ...) {
#ifndef NG_TEST_HARNESS
    if (prio <= 3) return 0;
#endif
    va_list ap;
    va_start(ap, fmt);
    int r = bionic_android_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return r;
}

int bionic_clock_gettime(int clock_id, struct timespec *tp) {
    if (!tp) { bionic_errno_set_bionic(22); return -1; }
    if (clock_id == 0 || clock_id == 5 || clock_id == 8 || clock_id == 11) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        tp->tv_sec = tv.tv_sec;
        tp->tv_nsec = tv.tv_usec * 1000L;
    } else {
        uint64_t us = sceKernelGetProcessTimeWide();
        tp->tv_sec = (time_t)(us / 1000000ULL);
        tp->tv_nsec = (long)((us % 1000000ULL) * 1000ULL);
    }
    return 0;
}

int bionic_gettimeofday(struct timeval *tv, void *tz) {
    (void)tz;
    if (tv) gettimeofday(tv, NULL);
    return 0;
}

int bionic_nanosleep(const struct timespec *req, struct timespec *rem) {
    if (req) {
        uint64_t us = (uint64_t)req->tv_sec * 1000000ULL + (uint64_t)req->tv_nsec / 1000ULL;
        if (us == 0 && req->tv_nsec > 0) us = 1;
        sceKernelDelayThread((SceUInt)us);
    }
    if (rem) { rem->tv_sec = 0; rem->tv_nsec = 0; }
    return 0;
}

int bionic_usleep(unsigned int usec) {
    sceKernelDelayThread(usec);
    return 0;
}

int bionic_sched_yield(void) {
    sceKernelDelayThread(0);
    return 0;
}

long bionic_sysconf(int name) {
    switch (name) {
        case 0x0027: /* _SC_PAGESIZE */
        case 0x0028: /* _SC_PAGE_SIZE */
            return 4096;
        case 0x0060: /* _SC_NPROCESSORS_CONF */
        case 0x0061: /* _SC_NPROCESSORS_ONLN */
            return 3;
        case 0x0002: /* _SC_CLK_TCK */
            return 100;
        case 0x0062: /* _SC_PHYS_PAGES */
            return 112500;
        default:
            return 4096;
    }
}

unsigned long bionic_getauxval(unsigned long type) {
    if (type == 16) { /* AT_HWCAP: VFP (0x40) | NEON (0x1000) | VFPv3 (0x2000) */
        return 0x00003040UL;
    }
    return 0;
}

int bionic_getpid(void)  { return 1000; }
int bionic_getuid(void)  { return 10000; }
int bionic_geteuid(void) { return 10000; }
int bionic_getgid(void)  { return 10000; }
int bionic_getegid(void) { return 10000; }
unsigned int bionic_alarm(unsigned int seconds) { (void)seconds; return 0; }
mode_t bionic_umask(mode_t mask) { (void)mask; return 0022; }
int bionic_system(const char *cmd) {
    LOGW("system(\"%s\") blocked -> ENOSYS", cmd ? cmd : "(null)");
    bionic_errno_set_bionic(38); /* ENOSYS */
    return -1;
}

/* Futex emulation for ARM EABI __NR_futex (240) */
#define FUTEX_BUCKETS 32
typedef struct {
    SceKernelLwMutexWork mtx;
    SceKernelLwCondWork  cond;
} FutexBucket;

static FutexBucket          g_futex_buckets[FUTEX_BUCKETS];
static volatile int         g_futex_inited = 0;
static SceKernelLwMutexWork g_futex_init_mtx;
static volatile int         g_futex_init_mtx_ready = 0;

static void ensure_futex_init(void) {
    if (__atomic_load_n(&g_futex_inited, __ATOMIC_ACQUIRE)) return;
    if (!g_futex_init_mtx_ready) {
        sceKernelCreateLwMutex(&g_futex_init_mtx, "ng_futex_init", 0, 0, NULL);
        g_futex_init_mtx_ready = 1;
    }
    sceKernelLockLwMutex(&g_futex_init_mtx, 1, NULL);
    if (!g_futex_inited) {
        for (int i = 0; i < FUTEX_BUCKETS; i++) {
            sceKernelCreateLwMutex(&g_futex_buckets[i].mtx, "ng_futex_m", 0, 0, NULL);
            sceKernelCreateLwCond(&g_futex_buckets[i].cond, "ng_futex_c", 0, &g_futex_buckets[i].mtx, NULL);
        }
        __atomic_store_n(&g_futex_inited, 1, __ATOMIC_RELEASE);
    }
    sceKernelUnlockLwMutex(&g_futex_init_mtx, 1);
}

static long bionic_futex(volatile int *uaddr, int op, int val, const struct timespec *timeout) {
    if (!uaddr) { bionic_errno_set_bionic(22); return -1; }
    ensure_futex_init();
    int cmd = op & 0x7F;
    FutexBucket *b = &g_futex_buckets[((uintptr_t)uaddr >> 2) & (FUTEX_BUCKETS - 1)];

    if (cmd == 0) { /* FUTEX_WAIT */
        sceKernelLockLwMutex(&b->mtx, 1, NULL);
        if (__atomic_load_n(uaddr, __ATOMIC_SEQ_CST) != val) {
            sceKernelUnlockLwMutex(&b->mtx, 1);
            bionic_errno_set_bionic(11); /* EAGAIN */
            return -1;
        }
        int rc;
        if (timeout) {
            uint64_t us = (uint64_t)timeout->tv_sec * 1000000ULL + (uint64_t)timeout->tv_nsec / 1000ULL;
            if (us == 0) {
                sceKernelUnlockLwMutex(&b->mtx, 1);
                bionic_errno_set_bionic(110); /* ETIMEDOUT */
                return -1;
            }
            SceUInt to = (us > 0x7fffffffULL) ? 0x7fffffffU : (SceUInt)us;
            rc = sceKernelWaitLwCond(&b->cond, &to);
            sceKernelUnlockLwMutex(&b->mtx, 1);
            if (rc < 0) { bionic_errno_set_bionic(110); return -1; }
            return 0;
        }
        rc = sceKernelWaitLwCond(&b->cond, NULL);
        sceKernelUnlockLwMutex(&b->mtx, 1);
        return (rc >= 0) ? 0 : -1;
    } else if (cmd == 1) { /* FUTEX_WAKE */
        sceKernelLockLwMutex(&b->mtx, 1, NULL);
        if (val > 0) sceKernelSignalLwCondAll(&b->cond);
        sceKernelUnlockLwMutex(&b->mtx, 1);
        return val > 0 ? val : 0;
    }
    return 0;
}

long bionic_syscall(long number, ...) {
    if (number == 224) return (long)sceKernelGetThreadId(); /* __NR_gettid */
    if (number == 240) { /* __NR_futex */
        va_list ap;
        va_start(ap, number);
        volatile int *uaddr = va_arg(ap, volatile int *);
        int op = va_arg(ap, int);
        int val = va_arg(ap, int);
        const struct timespec *timeout = va_arg(ap, const struct timespec *);
        va_end(ap);
        return bionic_futex(uaddr, op, val, timeout);
    }
    return 0;
}

int bionic_sigaction(int signum, const void *act, void *oldact) {
    (void)signum; (void)act;
    if (oldact) memset(oldact, 0, 20);
    return 0;
}
void *bionic_bsd_signal(int signum, void *handler) { (void)signum; (void)handler; return NULL; }
int bionic_raise(int sig) { LOGW("raise(%d)", sig); return 0; }
int bionic_kill(int pid, int sig) { LOGW("kill(%d, %d)", pid, sig); return 0; }

/* --------------------------------------------------------------------------
 * dlopen / dlsym / dlclose / dlerror
 * CRITICAL (analysis/M0_ELF_IMPORTS.md §2.4):
 *   - libOpenSLES.so (7 syms incl. valid SL_IID_* pointers for ldr r0, [r4, #0])
 *   - libandroid.so  (4 AAsset* non-crashing stubs, called without NULL check)
 *   - libc.so        (getauxval)
 *   - bionic_dlerror() MUST return NULL after any successful dlopen / dlsym!
 * -------------------------------------------------------------------------- */
void *bionic_dlopen(const char *filename, int flags) {
    (void)flags;
    g_dlerror_msg = NULL;
    if (!filename) return DL_HANDLE_LIBC;
    LOGI("dlopen(\"%s\", 0x%x)", filename, flags);

    so_module *m = so_find_module(filename);
    if (m) return m;

    if (strstr(filename, "libOpenSLES") != NULL) return DL_HANDLE_OPENSLES;
    if (strstr(filename, "libandroid")  != NULL) return DL_HANDLE_ANDROID;
    if (strstr(filename, "libGLES")     != NULL) return DL_HANDLE_GLES;
    if (strstr(filename, "libEGL")      != NULL) return DL_HANDLE_EGL;
    if (strstr(filename, "libc.so")     != NULL || strstr(filename, "libm.so") != NULL ||
        strstr(filename, "libdl.so")    != NULL || strstr(filename, "liblog.so") != NULL ||
        strstr(filename, "libz.so")     != NULL) {
        return DL_HANDLE_LIBC;
    }

    g_dlerror_msg = "library not found";
    LOGW("dlopen(\"%s\") -> NULL", filename);
    return NULL;
}

void *bionic_dlsym(void *handle, const char *symbol) {
    g_dlerror_msg = NULL;
    if (!symbol) {
        g_dlerror_msg = "null symbol";
        return NULL;
    }

    if (handle == DL_HANDLE_OPENSLES) {
        if (strcmp(symbol, "slCreateEngine") == 0)             return (void *)&ng_slCreateEngine;
        if (strcmp(symbol, "SL_IID_ENGINE") == 0)              return (void *)&g_ng_sl_iid_engine;
        if (strcmp(symbol, "SL_IID_ENVIRONMENTALREVERB") == 0) return (void *)&g_ng_sl_iid_envreverb;
        if (strcmp(symbol, "SL_IID_PLAY") == 0)                return (void *)&g_ng_sl_iid_play;
        if (strcmp(symbol, "SL_IID_SEEK") == 0)                return (void *)&g_ng_sl_iid_seek;
        if (strcmp(symbol, "SL_IID_MUTESOLO") == 0)            return (void *)&g_ng_sl_iid_mutesolo;
        if (strcmp(symbol, "SL_IID_VOLUME") == 0)              return (void *)&g_ng_sl_iid_volume;
        g_dlerror_msg = "symbol not found in libOpenSLES.so";
        LOGW("dlsym(libOpenSLES.so, \"%s\") -> NULL", symbol);
        return NULL;
    }

    if (handle == DL_HANDLE_ANDROID) {
        if (strcmp(symbol, "AAssetManager_fromJava") == 0)    return (void *)&ndk_AAssetManager_fromJava;
        if (strcmp(symbol, "AAssetManager_open") == 0)        return (void *)&ndk_AAssetManager_open;
        if (strcmp(symbol, "AAsset_openFileDescriptor") == 0) return (void *)&ndk_AAsset_openFileDescriptor;
        if (strcmp(symbol, "AAsset_close") == 0)              return (void *)&ndk_AAsset_close;
        uintptr_t dp = dynlib_lookup(symbol);
        if (dp) return (void *)dp;
        g_dlerror_msg = "symbol not found in libandroid.so";
        LOGW("dlsym(libandroid.so, \"%s\") -> NULL", symbol);
        return NULL;
    }

    if (handle == DL_HANDLE_GLES || handle == DL_HANDLE_EGL) {
        uintptr_t dp = dynlib_lookup(symbol);
        if (dp) return (void *)dp;
        void *gp = vglGetProcAddress(symbol);
        if (gp) return gp;
        g_dlerror_msg = "symbol not found in libGLES";
        return NULL;
    }

    if (handle == DL_HANDLE_LIBC || handle == NULL || handle == (void *)-1) {
        if (strcmp(symbol, "getauxval") == 0) return (void *)&bionic_getauxval;
        uintptr_t dp = dynlib_lookup(symbol);
        if (dp) return (void *)dp;
        so_module *cc = so_find_module("libcocos2dcpp.so");
        if (cc) {
            uintptr_t s = so_symbol(cc, symbol);
            if (s) return (void *)s;
        }
        so_module *ff = so_find_module("libffmpeg.so");
        if (ff) {
            uintptr_t s = so_symbol(ff, symbol);
            if (s) return (void *)s;
        }
        g_dlerror_msg = "symbol not found";
        LOGW("dlsym(%p, \"%s\") -> NULL", handle, symbol);
        return NULL;
    }

    so_module *mod = (so_module *)handle;
    uintptr_t sym = so_symbol(mod, symbol);
    if (!sym) {
        g_dlerror_msg = "symbol not found in module";
        LOGW("dlsym(%s, \"%s\") -> NULL", mod->soname ? mod->soname : "?", symbol);
    }
    return (void *)sym;
}

int bionic_dlclose(void *handle) {
    (void)handle;
    g_dlerror_msg = NULL;
    return 0;
}

const char *bionic_dlerror(void) {
    const char *m = g_dlerror_msg;
    g_dlerror_msg = NULL;
    return m;
}

/* --------------------------------------------------------------------------
 * Runtime / Unwind / Exit
 * -------------------------------------------------------------------------- */
void bionic_stack_chk_fail(void) {
    LOGE("FATAL: __stack_chk_fail called from %p", __builtin_return_address(0));
    ng_log_flush();
    sceClibAbort();
}

void bionic_abort(void) {
    LOGE("FATAL: abort() called from %p", __builtin_return_address(0));
    ng_log_flush();
    sceClibAbort();
}

void bionic_exit(int status) {
    LOGE("exit(%d) called from %p", status, __builtin_return_address(0));
    ng_log_close();
    sceKernelExitProcess(status);
}

int bionic_cxa_atexit(void (*func)(void *), void *arg, void *dso_handle) {
    (void)func; (void)arg; (void)dso_handle;
    return 0;
}

void bionic_cxa_finalize(void *dso_handle) {
    (void)dso_handle;
}

void *bionic_gnu_Unwind_Find_exidx(void *pc, int *pcount) {
    so_module *m = so_find_module_by_addr((uintptr_t)pc);
    if (m && m->exidx_base && m->exidx_size) {
        if (pcount) *pcount = (int)(m->exidx_size / 8u);
        return (void *)m->exidx_base;
    }
    if (pcount) *pcount = 0;
    return NULL;
}
