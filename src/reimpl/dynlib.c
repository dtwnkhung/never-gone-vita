/*
 * dynlib.c — Complete 398-symbol merged platform UND dynamic import table for
 * Never Gone PS Vita (libffmpeg.so + libcocos2dcpp.so).
 *
 * Covers:
 *   - All 68 mandatory pcs("aapcs") softfp trampolines (2 libc + 59 libm + 7 GLES2)
 *     registered strictly BEFORE any vglGetProcAddress() fallback!
 *   - All 149 libc / Bionic / stdio / stdlib / string / ctype / wchar / time / signal symbols
 *     including Bionic double-indirection globals _ctype_, _tolower_tab_, _toupper_tab_, __sF
 *   - All 22 pthread / semaphore symbols
 *   - All 16 zlib symbols (required by libffmpeg.so loaded first)
 *   - All 56 POSIX file I/O, filesystem, mmap & offline fail-fast socket symbols
 *   - All 4 dlfcn symbols (libOpenSLES.so, libandroid.so, libc.so)
 *   - All 6 C++ runtime / unwind ABI symbols
 *   - 1 Android logging symbol (__android_log_print)
 *   - 85 OpenGL ES 2.0 symbols (7 pcs("aapcs") + 5 shims here, 73 via vglGetProcAddress)
 */
#include "reimpl/dynlib.h"
#include "reimpl/bionic_errno.h"
#include "reimpl/bionic_io.h"
#include "reimpl/bionic_pthread.h"
#include "reimpl/bionic_sys.h"
#include "reimpl/egl_shim.h"
#include "reimpl/logger.h"

#include <ctype.h>
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <locale.h>
#include <malloc.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#include <zlib.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

/* --------------------------------------------------------------------------
 * Small POSIX / BSD / Offline-Safe Helpers
 * -------------------------------------------------------------------------- */
static int ret0(void) { return 0; }
static int ret1(void) { return 1; }
static int retm1_enosys(void) { bionic_errno_set_bionic(38); return -1; } /* ENOSYS */
static int retm1_enet(void)   { bionic_errno_set_bionic(101); return -1; } /* ENETUNREACH */
static void *retnull(void)    { return NULL; }

static uint32_t g_arc4_state = 0;
static uint32_t ng_arc4random(void) {
    uint32_t x = __atomic_load_n(&g_arc4_state, __ATOMIC_RELAXED);
    if (x == 0) {
        x = (uint32_t)(sceKernelGetProcessTimeWide() ^ 0x9e3779b9ULL);
        if (x == 0) x = 0x2468ace1u;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    __atomic_store_n(&g_arc4_state, x, __ATOMIC_RELAXED);
    return x;
}

static uint64_t g_rand48_state = 0x1234abcd330eULL;
static void ng_srand48(long seedval) {
    g_rand48_state = (((uint64_t)(uint32_t)seedval) << 16) | 0x330eULL;
}
static long ng_lrand48(void) {
    g_rand48_state = (g_rand48_state * 0x5deece66dULL + 0xbULL) & 0xffffffffffffULL;
    return (long)((g_rand48_state >> 17) & 0x7fffffffULL);
}

static void ng_bzero(void *s, size_t n) {
    if (s && n > 0) sceClibMemset(s, 0, n);
}

static char *ng_basename(char *path) {
    static char s_dot[] = ".";
    static char s_slash[] = "/";
    if (!path || !path[0]) return s_dot;
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/') {
        path[--len] = '\0';
    }
    if (len == 1 && path[0] == '/') return s_slash;
    char *slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

static size_t ng_strlcpy(char *dst, const char *src, size_t size) {
    size_t slen = strlen(src);
    if (size > 0) {
        size_t copy = slen >= size ? size - 1 : slen;
        memcpy(dst, src, copy);
        dst[copy] = '\0';
    }
    return slen;
}

static void *ng_memmem(const void *haystack, size_t hlen, const void *needle, size_t nlen) {
    if (nlen == 0) return (void *)haystack;
    if (hlen < nlen) return NULL;
    const uint8_t *h = (const uint8_t *)haystack;
    const uint8_t *n = (const uint8_t *)needle;
    for (size_t i = 0; i <= hlen - nlen; i++) {
        if (h[i] == n[0] && memcmp(h + i, n, nlen) == 0) return (void *)(h + i);
    }
    return NULL;
}

static void *ng_memrchr(const void *s, int c, size_t n) {
    const uint8_t *p = (const uint8_t *)s;
    uint8_t ch = (uint8_t)c;
    while (n > 0) {
        n--;
        if (p[n] == ch) return (void *)(p + n);
    }
    return NULL;
}

static char *ng_getenv(const char *name) {
    if (!name) return NULL;
    if (strcmp(name, "HOME") == 0) return DATA_PATH;
    if (strcmp(name, "TMPDIR") == 0 || strcmp(name, "TMP") == 0) return DATA_PATH "cache";
    return NULL;
}

static void *ng_getpwuid(int uid) { (void)uid; return NULL; }
static int   ng_fork(void) { bionic_errno_set_bionic(38); return -1; }
static int   ng_execl(const char *p, const char *a, ...) { (void)p; (void)a; bionic_errno_set_bionic(38); return -1; }
static int   ng_waitpid(int pid, int *st, int opt) { (void)pid; (void)st; (void)opt; bionic_errno_set_bionic(10); return -1; }

static int  ng_sigsetjmp(jmp_buf env, int savemask) { (void)savemask; return setjmp(env); }
static void ng_siglongjmp(jmp_buf env, int val) { longjmp(env, val); }

/* Offline fail-fast network stubs */
static const char *ng_gai_strerror(int e) { (void)e; return "offline"; }
static int         ng_gethostname(char *name, size_t len) {
    if (name && len > 0) snprintf(name, len, "psvita");
    return 0;
}
static uint32_t    ng_inet_addr(const char *cp) { (void)cp; return 0xffffffffu; }
static int         ng_inet_aton(const char *cp, void *inp) { (void)cp; (void)inp; return 0; }
static char       *ng_inet_ntoa(uint32_t in) { (void)in; return "127.0.0.1"; }
static int         ng_inet_pton(int af, const char *src, void *dst) { (void)af; (void)src; (void)dst; return 0; }
static const char *ng_inet_ntop(int af, const void *src, char *dst, size_t sz) {
    (void)af; (void)src;
    if (dst && sz > 0) snprintf(dst, sz, "127.0.0.1");
    return dst;
}
static unsigned int ng_if_nametoindex(const char *ifname) { (void)ifname; return 0; }
static int ng_poll(void *fds, unsigned long nfds, int timeout) {
    (void)fds; (void)nfds;
    if (timeout > 0) bionic_usleep((unsigned int)timeout * 1000u);
    return 0;
}
static int ng_select(int nfds, void *rf, void *wf, void *ef, struct timeval *tv) {
    (void)nfds; (void)rf; (void)wf; (void)ef;
    if (tv && (tv->tv_sec > 0 || tv->tv_usec > 0)) {
        bionic_usleep((unsigned int)(tv->tv_sec * 1000000 + tv->tv_usec));
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * ALL 61 Non-GL Mandatory pcs("aapcs") SoftFP Trampolines
 * (2 libc: difftime, strtod + 59 libm incl. all 18 Never Gone-specific!)
 * -------------------------------------------------------------------------- */
#ifdef __arm__
#define SFP __attribute__((pcs("aapcs")))
#else
#define SFP
#endif

#define SFP_D1(fn) static SFP double sfp_##fn(double a) { return fn(a); }
#define SFP_F1(fn) static SFP float  sfp_##fn(float a)  { return fn(a); }
#define SFP_D2(fn) static SFP double sfp_##fn(double a, double b) { return fn(a, b); }
#define SFP_F2(fn) static SFP float  sfp_##fn(float a, float b)   { return fn(a, b); }

/* 2 libc float/double */
static SFP double sfp_difftime(time_t t1, time_t t0) { return difftime(t1, t0); }
static SFP double sfp_strtod(const char *s, char **e) { return strtod(s, e); }

/* 59 libm float/double */
static SFP int       sfp___isfinite(double x)  { return isfinite(x) ? 1 : 0; }
static SFP int       sfp___isfinitef(float x)  { return isfinite(x) ? 1 : 0; }
static SFP int       sfp___isinf(double x)     { return isinf(x) ? 1 : 0; }
static SFP int       sfp___isinff(float x)     { return isinf(x) ? 1 : 0; }
static SFP int       sfp_isnanf(float x)       { return isnan(x) ? 1 : 0; }
static SFP long long sfp_llrint(double x)      { return llrint(x); }
static SFP long long sfp_llrintf(float x)      { return llrintf(x); }
static SFP long      sfp_lrint(double x)       { return lrint(x); }
static SFP long      sfp_lrintf(float x)       { return lrintf(x); }
static SFP double    sfp_frexp(double x, int *exp)    { return frexp(x, exp); }
static SFP double    sfp_ldexp(double x, int exp)     { return ldexp(x, exp); }
static SFP float     sfp_ldexpf(float x, int exp)     { return ldexpf(x, exp); }
static SFP double    sfp_modf(double x, double *iptr) { return modf(x, iptr); }

SFP_D1(acos)   SFP_F1(acosf)
SFP_D1(asin)   SFP_F1(asinf)
SFP_D1(atan)   SFP_F1(atanf)
SFP_D2(atan2)  SFP_F2(atan2f)
SFP_D1(cbrt)   SFP_F1(cbrtf)
SFP_D1(ceil)   SFP_F1(ceilf)
SFP_D1(cos)    SFP_F1(cosf)   SFP_D1(cosh)
SFP_D1(exp)    SFP_F1(expf)   SFP_D1(exp2)  SFP_F1(exp2f)
SFP_D1(fabs)
SFP_D1(floor)  SFP_F1(floorf)
SFP_D2(fmax)   SFP_D2(fmin)
SFP_D2(fmod)   SFP_F2(fmodf)
SFP_D2(hypot)
SFP_D1(log)    SFP_F1(logf)   SFP_D1(log10) SFP_F1(log10f)
SFP_D2(pow)    SFP_F2(powf)
SFP_D1(rint)   SFP_D1(round)  SFP_F1(roundf)
SFP_D1(sin)    SFP_F1(sinf)   SFP_D1(sinh)
SFP_D1(sqrt)   SFP_F1(sqrtf)
SFP_D1(tan)    SFP_F1(tanf)   SFP_D1(tanh)
SFP_D1(trunc)  SFP_F1(truncf)

/* --------------------------------------------------------------------------
 * Master Dynamic Symbol Table (Registered BEFORE vglGetProcAddress!)
 * -------------------------------------------------------------------------- */
static const so_default_dynlib g_default_dynlib[] = {
    /* CRITICAL: 7 pcs("aapcs") GLES2 float trampolines + 5 GLES2 shims FIRST */
    { "glClearColor",    (uintptr_t)&sfp_glClearColor },
    { "glClearDepthf",   (uintptr_t)&sfp_glClearDepthf },
    { "glLineWidth",     (uintptr_t)&sfp_glLineWidth },
    { "glUniform1f",     (uintptr_t)&sfp_glUniform1f },
    { "glUniform2f",     (uintptr_t)&sfp_glUniform2f },
    { "glUniform3f",     (uintptr_t)&sfp_glUniform3f },
    { "glUniform4f",     (uintptr_t)&sfp_glUniform4f },
    { "glShaderSource",  (uintptr_t)&gl_shim_ShaderSource },
    { "glCompileShader", (uintptr_t)&gl_shim_CompileShader },
    { "glDeleteProgram", (uintptr_t)&gl_shim_DeleteProgram },
    { "glGetIntegerv",   (uintptr_t)&gl_shim_GetIntegerv },
    { "glGetString",     (uintptr_t)&gl_shim_GetString },

    /* 1. libc / Bionic / stdio / stdlib / string / ctype / time / locale / wchar / signals (149) */
    { "__assert2",         (uintptr_t)&bionic_assert2 },
    { "__errno",           (uintptr_t)&bionic_errno },
    { "__sF",              (uintptr_t)&_bionic_sF },
    { "__stack_chk_fail",  (uintptr_t)&bionic_stack_chk_fail },
    { "__stack_chk_guard", (uintptr_t)&bionic_stack_chk_guard },
    { "_ctype_",           (uintptr_t)&_bionic_ctype_ },
    { "_tolower_tab_",     (uintptr_t)&_bionic_tolower_tab_ },
    { "_toupper_tab_",     (uintptr_t)&_bionic_toupper_tab_ },
    { "abort",             (uintptr_t)&bionic_abort },
    { "alarm",             (uintptr_t)&bionic_alarm },
    { "arc4random",        (uintptr_t)&ng_arc4random },
    { "atoi",              (uintptr_t)&atoi },
    { "atol",              (uintptr_t)&atol },
    { "basename",          (uintptr_t)&ng_basename },
    { "bsd_signal",        (uintptr_t)&bionic_bsd_signal },
    { "bsearch",           (uintptr_t)&bsearch },
    { "btowc",             (uintptr_t)&btowc },
    { "bzero",             (uintptr_t)&ng_bzero },
    { "calloc",            (uintptr_t)&calloc },
    { "clock",             (uintptr_t)&clock },
    { "clock_gettime",     (uintptr_t)&bionic_clock_gettime },
    { "difftime",          (uintptr_t)&sfp_difftime },
    { "execl",             (uintptr_t)&ng_execl },
    { "exit",              (uintptr_t)&bionic_exit },
    { "fclose",            (uintptr_t)&bionic_fclose },
    { "fdopen",            (uintptr_t)&bionic_fdopen },
    { "fflush",            (uintptr_t)&bionic_fflush },
    { "fgets",             (uintptr_t)&bionic_fgets },
    { "fopen",             (uintptr_t)&bionic_fopen },
    { "fork",              (uintptr_t)&ng_fork },
    { "fprintf",           (uintptr_t)&bionic_fprintf },
    { "fputc",             (uintptr_t)&bionic_fputc },
    { "fputs",             (uintptr_t)&bionic_fputs },
    { "fread",             (uintptr_t)&bionic_fread },
    { "free",              (uintptr_t)&free },
    { "freopen",           (uintptr_t)&bionic_freopen },
    { "fscanf",            (uintptr_t)&bionic_fscanf },
    { "fseek",             (uintptr_t)&bionic_fseek },
    { "ftell",             (uintptr_t)&bionic_ftell },
    { "fwrite",            (uintptr_t)&bionic_fwrite },
    { "getc",              (uintptr_t)&bionic_getc },
    { "getegid",           (uintptr_t)&bionic_getegid },
    { "getenv",            (uintptr_t)&ng_getenv },
    { "geteuid",           (uintptr_t)&bionic_geteuid },
    { "getgid",            (uintptr_t)&bionic_getgid },
    { "getopt",            (uintptr_t)&getopt },
    { "getpid",            (uintptr_t)&bionic_getpid },
    { "getpwuid",          (uintptr_t)&ng_getpwuid },
    { "gettimeofday",      (uintptr_t)&bionic_gettimeofday },
    { "getuid",            (uintptr_t)&bionic_getuid },
    { "getwc",             (uintptr_t)&bionic_getwc },
    { "gmtime",            (uintptr_t)&gmtime },
    { "gmtime_r",          (uintptr_t)&gmtime_r },
    { "iswctype",          (uintptr_t)&iswctype },
    { "kill",              (uintptr_t)&bionic_kill },
    { "localtime",         (uintptr_t)&localtime },
    { "localtime_r",       (uintptr_t)&localtime_r },
    { "longjmp",           (uintptr_t)&longjmp },
    { "lrand48",           (uintptr_t)&ng_lrand48 },
    { "malloc",            (uintptr_t)&malloc },
    { "mbrtowc",           (uintptr_t)&mbrtowc },
    { "memalign",          (uintptr_t)&memalign },
    { "memchr",            (uintptr_t)&sceClibMemchr },
    { "memcmp",            (uintptr_t)&memcmp },
    { "memcpy",            (uintptr_t)&sceClibMemcpy },
    { "memmem",            (uintptr_t)&ng_memmem },
    { "memmove",           (uintptr_t)&sceClibMemmove },
    { "memrchr",           (uintptr_t)&ng_memrchr },
    { "memset",            (uintptr_t)&sceClibMemset },
    { "mktime",            (uintptr_t)&mktime },
    { "nanosleep",         (uintptr_t)&bionic_nanosleep },
    { "optarg",            (uintptr_t)&optarg },
    { "optind",            (uintptr_t)&optind },
    { "perror",            (uintptr_t)&bionic_perror },
    { "printf",            (uintptr_t)&bionic_printf },
    { "putc",              (uintptr_t)&bionic_putc },
    { "puts",              (uintptr_t)&bionic_puts },
    { "putwc",             (uintptr_t)&bionic_putwc },
    { "qsort",             (uintptr_t)&qsort },
    { "raise",             (uintptr_t)&bionic_raise },
    { "realloc",           (uintptr_t)&realloc },
    { "sched_yield",       (uintptr_t)&bionic_sched_yield },
    { "setjmp",            (uintptr_t)&setjmp },
    { "setlocale",         (uintptr_t)&setlocale },
    { "setvbuf",           (uintptr_t)&bionic_setvbuf },
    { "sigaction",         (uintptr_t)&bionic_sigaction },
    { "siglongjmp",        (uintptr_t)&ng_siglongjmp },
    { "sigsetjmp",         (uintptr_t)&ng_sigsetjmp },
    { "snprintf",          (uintptr_t)&bionic_snprintf },
    { "sprintf",           (uintptr_t)&bionic_sprintf },
    { "srand48",           (uintptr_t)&ng_srand48 },
    { "sscanf",            (uintptr_t)&bionic_sscanf },
    { "strcasecmp",        (uintptr_t)&strcasecmp },
    { "strcat",            (uintptr_t)&strcat },
    { "strchr",            (uintptr_t)&sceClibStrchr },
    { "strcmp",            (uintptr_t)&strcmp },
    { "strcoll",           (uintptr_t)&strcoll },
    { "strcpy",            (uintptr_t)&strcpy },
    { "strcspn",           (uintptr_t)&strcspn },
    { "strdup",            (uintptr_t)&strdup },
    { "strerror",          (uintptr_t)&bionic_strerror },
    { "strerror_r",        (uintptr_t)&bionic_strerror_r },
    { "strftime",          (uintptr_t)&strftime },
    { "strlcpy",           (uintptr_t)&ng_strlcpy },
    { "strlen",            (uintptr_t)&strlen },
    { "strncasecmp",       (uintptr_t)&sceClibStrncasecmp },
    { "strncmp",           (uintptr_t)&sceClibStrncmp },
    { "strncpy",           (uintptr_t)&strncpy },
    { "strpbrk",           (uintptr_t)&strpbrk },
    { "strrchr",           (uintptr_t)&sceClibStrrchr },
    { "strspn",            (uintptr_t)&strspn },
    { "strstr",            (uintptr_t)&sceClibStrstr },
    { "strtod",            (uintptr_t)&sfp_strtod },
    { "strtok_r",          (uintptr_t)&strtok_r },
    { "strtol",            (uintptr_t)&strtol },
    { "strtoll",           (uintptr_t)&strtoll },
    { "strtoul",           (uintptr_t)&strtoul },
    { "strtoull",          (uintptr_t)&strtoull },
    { "strtoumax",         (uintptr_t)&strtoumax },
    { "strxfrm",           (uintptr_t)&strxfrm },
    { "syscall",           (uintptr_t)&bionic_syscall },
    { "sysconf",           (uintptr_t)&bionic_sysconf },
    { "system",            (uintptr_t)&bionic_system },
    { "time",              (uintptr_t)&time },
    { "tmpfile",           (uintptr_t)&bionic_tmpfile },
    { "tmpnam",            (uintptr_t)&bionic_tmpnam },
    { "towlower",          (uintptr_t)&towlower },
    { "towupper",          (uintptr_t)&towupper },
    { "umask",             (uintptr_t)&bionic_umask },
    { "ungetc",            (uintptr_t)&bionic_ungetc },
    { "ungetwc",           (uintptr_t)&bionic_ungetwc },
    { "usleep",            (uintptr_t)&bionic_usleep },
    { "vfprintf",          (uintptr_t)&bionic_vfprintf },
    { "vprintf",           (uintptr_t)&bionic_vprintf },
    { "vsnprintf",         (uintptr_t)&bionic_vsnprintf },
    { "vsprintf",          (uintptr_t)&bionic_vsprintf },
    { "waitpid",           (uintptr_t)&ng_waitpid },
    { "wcrtomb",           (uintptr_t)&wcrtomb },
    { "wcscoll",           (uintptr_t)&wcscoll },
    { "wcsftime",          (uintptr_t)&wcsftime },
    { "wcslen",            (uintptr_t)&wcslen },
    { "wcsxfrm",           (uintptr_t)&wcsxfrm },
    { "wctob",             (uintptr_t)&wctob },
    { "wctype",            (uintptr_t)&wctype },
    { "wmemchr",           (uintptr_t)&wmemchr },
    { "wmemcmp",           (uintptr_t)&wmemcmp },
    { "wmemcpy",           (uintptr_t)&wmemcpy },
    { "wmemmove",          (uintptr_t)&wmemmove },
    { "wmemset",           (uintptr_t)&wmemset },

    /* 2. pthread / semaphore (22) */
    { "pthread_cond_broadcast", (uintptr_t)&bionic_pthread_cond_broadcast },
    { "pthread_cond_destroy",   (uintptr_t)&bionic_pthread_cond_destroy },
    { "pthread_cond_init",      (uintptr_t)&bionic_pthread_cond_init },
    { "pthread_cond_signal",    (uintptr_t)&bionic_pthread_cond_signal },
    { "pthread_cond_wait",      (uintptr_t)&bionic_pthread_cond_wait },
    { "pthread_create",         (uintptr_t)&bionic_pthread_create },
    { "pthread_detach",         (uintptr_t)&bionic_pthread_detach },
    { "pthread_exit",           (uintptr_t)&bionic_pthread_exit },
    { "pthread_getspecific",    (uintptr_t)&bionic_pthread_getspecific },
    { "pthread_join",           (uintptr_t)&bionic_pthread_join },
    { "pthread_key_create",     (uintptr_t)&bionic_pthread_key_create },
    { "pthread_key_delete",     (uintptr_t)&bionic_pthread_key_delete },
    { "pthread_mutex_destroy",  (uintptr_t)&bionic_pthread_mutex_destroy },
    { "pthread_mutex_init",     (uintptr_t)&bionic_pthread_mutex_init },
    { "pthread_mutex_lock",     (uintptr_t)&bionic_pthread_mutex_lock },
    { "pthread_mutex_unlock",   (uintptr_t)&bionic_pthread_mutex_unlock },
    { "pthread_once",           (uintptr_t)&bionic_pthread_once },
    { "pthread_setspecific",    (uintptr_t)&bionic_pthread_setspecific },
    { "sem_destroy",            (uintptr_t)&bionic_sem_destroy },
    { "sem_init",               (uintptr_t)&bionic_sem_init },
    { "sem_post",               (uintptr_t)&bionic_sem_post },
    { "sem_wait",               (uintptr_t)&bionic_sem_wait },

    /* 3. Math (libm) — ALL 59 via pcs("aapcs") softfp trampolines */
    { "__isfinite",  (uintptr_t)&sfp___isfinite },
    { "__isfinitef", (uintptr_t)&sfp___isfinitef },
    { "__isinf",     (uintptr_t)&sfp___isinf },
    { "__isinff",    (uintptr_t)&sfp___isinff },
    { "acos",        (uintptr_t)&sfp_acos },
    { "acosf",       (uintptr_t)&sfp_acosf },
    { "asin",        (uintptr_t)&sfp_asin },
    { "asinf",       (uintptr_t)&sfp_asinf },
    { "atan",        (uintptr_t)&sfp_atan },
    { "atan2",       (uintptr_t)&sfp_atan2 },
    { "atan2f",      (uintptr_t)&sfp_atan2f },
    { "atanf",       (uintptr_t)&sfp_atanf },
    { "cbrt",        (uintptr_t)&sfp_cbrt },
    { "cbrtf",       (uintptr_t)&sfp_cbrtf },
    { "ceil",        (uintptr_t)&sfp_ceil },
    { "ceilf",       (uintptr_t)&sfp_ceilf },
    { "cos",         (uintptr_t)&sfp_cos },
    { "cosf",        (uintptr_t)&sfp_cosf },
    { "cosh",        (uintptr_t)&sfp_cosh },
    { "exp",         (uintptr_t)&sfp_exp },
    { "exp2",        (uintptr_t)&sfp_exp2 },
    { "exp2f",       (uintptr_t)&sfp_exp2f },
    { "expf",        (uintptr_t)&sfp_expf },
    { "fabs",        (uintptr_t)&sfp_fabs },
    { "floor",       (uintptr_t)&sfp_floor },
    { "floorf",      (uintptr_t)&sfp_floorf },
    { "fmax",        (uintptr_t)&sfp_fmax },
    { "fmin",        (uintptr_t)&sfp_fmin },
    { "fmod",        (uintptr_t)&sfp_fmod },
    { "fmodf",       (uintptr_t)&sfp_fmodf },
    { "frexp",       (uintptr_t)&sfp_frexp },
    { "hypot",       (uintptr_t)&sfp_hypot },
    { "isnanf",      (uintptr_t)&sfp_isnanf },
    { "ldexp",       (uintptr_t)&sfp_ldexp },
    { "ldexpf",      (uintptr_t)&sfp_ldexpf },
    { "llrint",      (uintptr_t)&sfp_llrint },
    { "llrintf",     (uintptr_t)&sfp_llrintf },
    { "log",         (uintptr_t)&sfp_log },
    { "log10",       (uintptr_t)&sfp_log10 },
    { "log10f",      (uintptr_t)&sfp_log10f },
    { "logf",        (uintptr_t)&sfp_logf },
    { "lrint",       (uintptr_t)&sfp_lrint },
    { "lrintf",      (uintptr_t)&sfp_lrintf },
    { "modf",        (uintptr_t)&sfp_modf },
    { "pow",         (uintptr_t)&sfp_pow },
    { "powf",        (uintptr_t)&sfp_powf },
    { "rint",        (uintptr_t)&sfp_rint },
    { "round",       (uintptr_t)&sfp_round },
    { "roundf",      (uintptr_t)&sfp_roundf },
    { "sin",         (uintptr_t)&sfp_sin },
    { "sinf",        (uintptr_t)&sfp_sinf },
    { "sinh",        (uintptr_t)&sfp_sinh },
    { "sqrt",        (uintptr_t)&sfp_sqrt },
    { "sqrtf",       (uintptr_t)&sfp_sqrtf },
    { "tan",         (uintptr_t)&sfp_tan },
    { "tanf",        (uintptr_t)&sfp_tanf },
    { "tanh",        (uintptr_t)&sfp_tanh },
    { "trunc",       (uintptr_t)&sfp_trunc },
    { "truncf",      (uintptr_t)&sfp_truncf },

    /* 5. zlib (16 — required by libffmpeg.so loaded first) */
    { "compress",         (uintptr_t)&compress },
    { "compress2",        (uintptr_t)&compress2 },
    { "deflate",          (uintptr_t)&deflate },
    { "deflateBound",     (uintptr_t)&deflateBound },
    { "deflateEnd",       (uintptr_t)&deflateEnd },
    { "deflateInit2_",    (uintptr_t)&deflateInit2_ },
    { "deflateInit_",     (uintptr_t)&deflateInit_ },
    { "deflateReset",     (uintptr_t)&deflateReset },
    { "inflate",          (uintptr_t)&inflate },
    { "inflateEnd",       (uintptr_t)&inflateEnd },
    { "inflateInit2_",    (uintptr_t)&inflateInit2_ },
    { "inflateInit_",     (uintptr_t)&inflateInit_ },
    { "inflateReset",     (uintptr_t)&inflateReset },
    { "inflateSync",      (uintptr_t)&inflateSync },
    { "uncompress",       (uintptr_t)&uncompress },
    { "zlibCompileFlags", (uintptr_t)&zlibCompileFlags },

    /* 6. POSIX Sockets / Network / File Descriptor I/O / Filesystem / mmap (56) */
    { "accept",         (uintptr_t)&retm1_enet },
    { "access",         (uintptr_t)&bionic_access },
    { "bind",           (uintptr_t)&retm1_enet },
    { "chmod",          (uintptr_t)&bionic_chmod },
    { "close",          (uintptr_t)&bionic_close },
    { "closedir",       (uintptr_t)&bionic_closedir },
    { "connect",        (uintptr_t)&retm1_enet },
    { "dup2",           (uintptr_t)&bionic_dup2 },
    { "fcntl",          (uintptr_t)&bionic_fcntl },
    { "freeaddrinfo",   (uintptr_t)&ret0 },
    { "fstat",          (uintptr_t)&bionic_fstat },
    { "gai_strerror",   (uintptr_t)&ng_gai_strerror },
    { "getaddrinfo",    (uintptr_t)&retm1_enet },
    { "gethostbyname",  (uintptr_t)&retnull },
    { "gethostname",    (uintptr_t)&ng_gethostname },
    { "getnameinfo",    (uintptr_t)&retm1_enet },
    { "getpeername",    (uintptr_t)&retm1_enet },
    { "getsockname",    (uintptr_t)&retm1_enet },
    { "getsockopt",     (uintptr_t)&retm1_enet },
    { "if_nametoindex", (uintptr_t)&ng_if_nametoindex },
    { "inet_addr",      (uintptr_t)&ng_inet_addr },
    { "inet_aton",      (uintptr_t)&ng_inet_aton },
    { "inet_ntoa",      (uintptr_t)&ng_inet_ntoa },
    { "inet_ntop",      (uintptr_t)&ng_inet_ntop },
    { "inet_pton",      (uintptr_t)&ng_inet_pton },
    { "ioctl",          (uintptr_t)&bionic_ioctl },
    { "isatty",         (uintptr_t)&bionic_isatty },
    { "listen",         (uintptr_t)&retm1_enet },
    { "lseek",          (uintptr_t)&bionic_lseek },
    { "lseek64",        (uintptr_t)&bionic_lseek64 },
    { "lstat",          (uintptr_t)&bionic_lstat },
    { "mkdir",          (uintptr_t)&bionic_mkdir },
    { "mkstemp",        (uintptr_t)&bionic_mkstemp },
    { "mmap",           (uintptr_t)&bionic_mmap },
    { "munmap",         (uintptr_t)&bionic_munmap },
    { "open",           (uintptr_t)&bionic_open },
    { "opendir",        (uintptr_t)&bionic_opendir },
    { "poll",           (uintptr_t)&ng_poll },
    { "read",           (uintptr_t)&bionic_read },
    { "readdir",        (uintptr_t)&bionic_readdir },
    { "recv",           (uintptr_t)&retm1_enet },
    { "recvfrom",       (uintptr_t)&retm1_enet },
    { "remove",         (uintptr_t)&bionic_unlink },
    { "rename",         (uintptr_t)&bionic_rename },
    { "rmdir",          (uintptr_t)&bionic_rmdir },
    { "select",         (uintptr_t)&ng_select },
    { "send",           (uintptr_t)&retm1_enet },
    { "sendto",         (uintptr_t)&retm1_enet },
    { "setsockopt",     (uintptr_t)&ret0 },
    { "shutdown",       (uintptr_t)&ret0 },
    { "socket",         (uintptr_t)&retm1_enet },
    { "socketpair",     (uintptr_t)&retm1_enet },
    { "stat",           (uintptr_t)&bionic_stat },
    { "unlink",         (uintptr_t)&bionic_unlink },
    { "write",          (uintptr_t)&bionic_write },
    { "writev",         (uintptr_t)&bionic_writev },

    /* 7. dlfcn (4) */
    { "dlclose", (uintptr_t)&bionic_dlclose },
    { "dlerror", (uintptr_t)&bionic_dlerror },
    { "dlopen",  (uintptr_t)&bionic_dlopen },
    { "dlsym",   (uintptr_t)&bionic_dlsym },

    /* 8. C++ Runtime / Unwind / ABI (6) */
    { "__cxa_atexit",            (uintptr_t)&bionic_cxa_atexit },
    { "__cxa_begin_cleanup",     (uintptr_t)&ret1 },
    { "__cxa_call_unexpected",   (uintptr_t)&bionic_abort },
    { "__cxa_finalize",          (uintptr_t)&bionic_cxa_finalize },
    { "__cxa_type_match",        (uintptr_t)&ret0 },
    { "__gnu_Unwind_Find_exidx", (uintptr_t)&bionic_gnu_Unwind_Find_exidx },

    /* 9. Android Logging (1 + helpers) */
    { "__android_log_print",  (uintptr_t)&bionic_android_log_print },
    { "__android_log_vprint", (uintptr_t)&bionic_android_log_vprint },
    { "__android_log_write",  (uintptr_t)&bionic_android_log_write },
};

int dynlib_resolve_module(const so_module *mod, int default_only) {
    return so_resolve(mod, g_default_dynlib, (int)sizeof(g_default_dynlib), default_only);
}

uintptr_t dynlib_lookup(const char *symbol) {
    if (!symbol) return 0;
    size_t n = sizeof(g_default_dynlib) / sizeof(g_default_dynlib[0]);
    for (size_t i = 0; i < n; i++) {
        if (strcmp(g_default_dynlib[i].symbol, symbol) == 0) {
            return g_default_dynlib[i].func;
        }
    }
    return 0;
}
