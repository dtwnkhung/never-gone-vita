#include "reimpl/logger.h"
#ifdef NG_TEST_HARNESS
#include "reimpl/test_harness.h"
#endif

#include <stdio.h>
#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#define LOG_BUF_CAP   (32u * 1024u)
#define LOG_FLUSH_THR (28u * 1024u)

static SceUID               g_log_fd = -1;
static SceKernelLwMutexWork g_log_mtx;
static int                  g_log_mtx_init = 0;

static char     g_log_buf[LOG_BUF_CAP];
static size_t   g_log_used = 0;
static uint64_t g_last_flush_us = 0;

static void flush_locked(void) {
    if (g_log_fd >= 0 && g_log_used > 0) {
        sceIoWrite(g_log_fd, g_log_buf, (SceSize)g_log_used);
        g_log_used = 0;
        g_last_flush_us = sceKernelGetProcessTimeWide();
    }
}

void ng_log_init(const char *path) {
    if (!g_log_mtx_init) {
        sceKernelCreateLwMutex(&g_log_mtx, "ng_log", 0, 0, NULL);
        g_log_mtx_init = 1;
    }
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/nevergone", 0777);

    sceKernelLockLwMutex(&g_log_mtx, 1, NULL);
    flush_locked();
    if (g_log_fd >= 0) {
        sceIoClose(g_log_fd);
        g_log_fd = -1;
    }
    if (path && path[0]) {
        sceIoRemove(path);
        g_log_fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    }
    g_log_used = 0;
    g_last_flush_us = sceKernelGetProcessTimeWide();
    sceKernelUnlockLwMutex(&g_log_mtx, 1);
}

void ng_log_flush(void) {
    if (!g_log_mtx_init) return;
    sceKernelLockLwMutex(&g_log_mtx, 1, NULL);
    flush_locked();
    sceKernelUnlockLwMutex(&g_log_mtx, 1);
}

void ng_log_close(void) {
    if (g_log_mtx_init) sceKernelLockLwMutex(&g_log_mtx, 1, NULL);
    flush_locked();
    if (g_log_fd >= 0) {
        sceIoClose(g_log_fd);
        g_log_fd = -1;
    }
    if (g_log_mtx_init) sceKernelUnlockLwMutex(&g_log_mtx, 1);
}

void ng_log_vprintf(const char *tag, const char *fmt, va_list ap) {
#ifndef NG_TEST_HARNESS
    /* Release build: drop DBG / AND-V / AND-D before formatting or locking */
    if (tag && ((tag[0] == 'D' && tag[1] == 'B' && tag[2] == 'G') ||
                (strcmp(tag, "AND-V") == 0) || (strcmp(tag, "AND-D") == 0))) {
        return;
    }
#endif
    char msg[1536];
    char line[1664];
    vsnprintf(msg, sizeof(msg), fmt ? fmt : "", ap);
    size_t mlen = strlen(msg);
    while (mlen > 0 && (msg[mlen - 1] == '\n' || msg[mlen - 1] == '\r')) {
        msg[--mlen] = '\0';
    }
    int n = snprintf(line, sizeof(line), "[NG][%s] %s\n", tag ? tag : "LOG", msg);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)(sizeof(line) - 1);

    int is_urgent = (tag && (tag[0] == 'E' || tag[0] == 'F'));

    if (g_log_mtx_init) sceKernelLockLwMutex(&g_log_mtx, 1, NULL);
#ifdef NG_TEST_HARNESS
    sceClibPrintf("%s", line);
#endif
    if (g_log_fd >= 0) {
        if (g_log_used + (size_t)n > LOG_BUF_CAP) {
            flush_locked();
        }
        if ((size_t)n <= LOG_BUF_CAP) {
            memcpy(g_log_buf + g_log_used, line, (size_t)n);
            g_log_used += (size_t)n;
        } else {
            sceIoWrite(g_log_fd, line, (SceSize)n);
        }
        uint64_t now = sceKernelGetProcessTimeWide();
#ifdef NG_TEST_HARNESS
        const uint64_t flush_interval_us = 2000000ULL;
#else
        const uint64_t flush_interval_us = 10000000ULL;
#endif
        if (is_urgent || g_log_used >= LOG_FLUSH_THR ||
            (now > g_last_flush_us && (now - g_last_flush_us) >= flush_interval_us)) {
            flush_locked();
        }
    }
    if (g_log_mtx_init) sceKernelUnlockLwMutex(&g_log_mtx, 1);

#ifdef NG_TEST_HARNESS
    test_harness_on_log(msg);
#endif
}

void ng_log_printf(const char *tag, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ng_log_vprintf(tag, fmt, ap);
    va_end(ap);
}
