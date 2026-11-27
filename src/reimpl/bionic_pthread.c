#include "reimpl/bionic_pthread.h"
#include "reimpl/bionic_errno.h"
#include "reimpl/logger.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#define BIONIC_MUTEX_INIT_NORMAL     0x0000u
#define BIONIC_MUTEX_INIT_RECURSIVE  0x4000u
#define BIONIC_MUTEX_INIT_ERRORCHECK 0x8000u

#define BIONIC_MUTEX_TYPE_NORMAL     0
#define BIONIC_MUTEX_TYPE_RECURSIVE  1
#define BIONIC_MUTEX_TYPE_ERRORCHECK 2

#define BIONIC_DETACHED_FLAG         0x00000001u

static SceKernelLwMutexWork g_init_mtx;
static volatile int         g_init_mtx_ready = 0;

static void lock_init_mtx(void) {
    if (!g_init_mtx_ready) {
        sceKernelCreateLwMutex(&g_init_mtx, "ng_pthr_init", 0, 0, NULL);
        g_init_mtx_ready = 1;
    }
    sceKernelLockLwMutex(&g_init_mtx, 1, NULL);
}

static void unlock_init_mtx(void) {
    sceKernelUnlockLwMutex(&g_init_mtx, 1);
}

static inline int is_heap_ptr(uint32_t v) {
    return (v >= 0x80000000u && (v & 3u) == 0u);
}

static uint64_t abstime_diff_us(const struct timespec *abstime) {
    uint64_t tgt_us = (uint64_t)abstime->tv_sec * 1000000ULL + (uint64_t)abstime->tv_nsec / 1000ULL;
    uint64_t now_us;
    if (abstime->tv_sec < 1000000000L) {
        now_us = sceKernelGetProcessTimeWide();
    } else {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
    }
    return (tgt_us > now_us) ? (tgt_us - now_us) : 0ULL;
}

static SceKernelLwMutexWork *alloc_lw_mutex(int recursive) {
    SceKernelLwMutexWork *m = (SceKernelLwMutexWork *)calloc(1, sizeof(SceKernelLwMutexWork));
    if (!m) return NULL;
    unsigned int attr = recursive ? SCE_KERNEL_MUTEX_ATTR_RECURSIVE : 0u;
    if (sceKernelCreateLwMutex(m, "ng_mtx", attr, 0, NULL) < 0) {
        free(m);
        return NULL;
    }
    return m;
}

static inline SceKernelLwMutexWork *ensure_mutex(bionic_mutex_t *m) {
    if (!m) return NULL;
    uint32_t v = __atomic_load_n(&m->value, __ATOMIC_ACQUIRE);
    if (is_heap_ptr(v)) return (SceKernelLwMutexWork *)(uintptr_t)v;
    lock_init_mtx();
    v = m->value;
    if (!is_heap_ptr(v)) {
        int rec = (v == BIONIC_MUTEX_INIT_RECURSIVE) ? 1 : 0;
        SceKernelLwMutexWork *real = alloc_lw_mutex(rec);
        __atomic_store_n(&m->value, (uint32_t)(uintptr_t)real, __ATOMIC_RELEASE);
        v = m->value;
    }
    unlock_init_mtx();
    return (SceKernelLwMutexWork *)(uintptr_t)v;
}

typedef struct {
    SceKernelLwCondWork   cond;
    SceKernelLwMutexWork *mtx;
    volatile int          created;
} vita_cond_impl;

static vita_cond_impl *ensure_cond(bionic_cond_t *c, SceKernelLwMutexWork *mtx) {
    if (!c) return NULL;
    uint32_t v = __atomic_load_n(&c->value, __ATOMIC_ACQUIRE);
    vita_cond_impl *impl = is_heap_ptr(v) ? (vita_cond_impl *)(uintptr_t)v : NULL;
    if (!impl) {
        lock_init_mtx();
        v = c->value;
        if (!is_heap_ptr(v)) {
            impl = (vita_cond_impl *)calloc(1, sizeof(vita_cond_impl));
            __atomic_store_n(&c->value, (uint32_t)(uintptr_t)impl, __ATOMIC_RELEASE);
        } else {
            impl = (vita_cond_impl *)(uintptr_t)v;
        }
        unlock_init_mtx();
    }
    if (impl && mtx && !__atomic_load_n(&impl->created, __ATOMIC_ACQUIRE)) {
        lock_init_mtx();
        if (!impl->created) {
            if (sceKernelCreateLwCond(&impl->cond, "ng_cond", 0, mtx, NULL) >= 0) {
                impl->mtx = mtx;
                __atomic_store_n(&impl->created, 1, __ATOMIC_RELEASE);
            }
        }
        unlock_init_mtx();
    }
    return impl;
}

typedef struct {
    SceUID       sema;
    volatile int count;
} vita_sem_impl;

static inline vita_sem_impl *ensure_sem(bionic_sem_t *s) {
    if (!s || !is_heap_ptr(s->value)) return NULL;
    return (vita_sem_impl *)(uintptr_t)s->value;
}

int bionic_pthread_create(pthread_t *thread, const bionic_pthread_attr_t *attr,
                          void *(*start)(void *), void *arg) {
    pthread_attr_t a;
    pthread_attr_init(&a);
    size_t stksz = (attr && attr->stack_size > 0) ? attr->stack_size : (512u * 1024u);
    if (stksz < 128u * 1024u) stksz = 128u * 1024u;
    if (stksz > 2u * 1024u * 1024u) stksz = 2u * 1024u * 1024u;
    pthread_attr_setstacksize(&a, stksz);
    if (attr && (attr->flags & BIONIC_DETACHED_FLAG)) {
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    }
    int rc = pthread_create(thread, &a, start, arg);
    pthread_attr_destroy(&a);
    return rc ? bionic_errno_from_newlib(rc) : 0;
}

void bionic_pthread_exit(void *retval) {
    pthread_exit(retval);
}

int bionic_pthread_join(pthread_t thread, void **retval) {
    int rc = pthread_join(thread, retval);
    return rc ? bionic_errno_from_newlib(rc) : 0;
}

int bionic_pthread_detach(pthread_t thread) {
    int rc = pthread_detach(thread);
    return rc ? bionic_errno_from_newlib(rc) : 0;
}

pthread_t bionic_pthread_self(void) { return pthread_self(); }
int bionic_pthread_equal(pthread_t t1, pthread_t t2) { return pthread_equal(t1, t2); }

int bionic_pthread_attr_init(bionic_pthread_attr_t *attr) {
    if (!attr) return 22;
    memset(attr, 0, sizeof(*attr));
    attr->stack_size = 512u * 1024u;
    return 0;
}
int bionic_pthread_attr_destroy(bionic_pthread_attr_t *attr) { (void)attr; return 0; }
int bionic_pthread_attr_setdetachstate(bionic_pthread_attr_t *attr, int state) {
    if (!attr) return 22;
    if (state) attr->flags |= BIONIC_DETACHED_FLAG;
    else attr->flags &= ~BIONIC_DETACHED_FLAG;
    return 0;
}
int bionic_pthread_attr_setstacksize(bionic_pthread_attr_t *attr, size_t stacksize) {
    if (!attr) return 22;
    attr->stack_size = stacksize;
    return 0;
}

int bionic_pthread_mutexattr_init(bionic_mutexattr_t *attr) {
    if (attr) *attr = BIONIC_MUTEX_TYPE_NORMAL;
    return 0;
}
int bionic_pthread_mutexattr_destroy(bionic_mutexattr_t *attr) { (void)attr; return 0; }
int bionic_pthread_mutexattr_settype(bionic_mutexattr_t *attr, int type) {
    if (attr) *attr = (uint32_t)type;
    return 0;
}

int bionic_pthread_mutex_init(bionic_mutex_t *mutex, const bionic_mutexattr_t *attr) {
    if (!mutex) return 22;
    int rec = (attr && *attr == BIONIC_MUTEX_TYPE_RECURSIVE) ? 1 : 0;
    SceKernelLwMutexWork *real = alloc_lw_mutex(rec);
    if (!real) return 12; /* ENOMEM */
    mutex->value = (uint32_t)(uintptr_t)real;
    return 0;
}

int bionic_pthread_mutex_destroy(bionic_mutex_t *mutex) {
    if (!mutex || !is_heap_ptr(mutex->value)) return 0;
    SceKernelLwMutexWork *real = (SceKernelLwMutexWork *)(uintptr_t)mutex->value;
    sceKernelDeleteLwMutex(real);
    free(real);
    mutex->value = 0;
    return 0;
}

int bionic_pthread_mutex_lock(bionic_mutex_t *mutex) {
    SceKernelLwMutexWork *real = ensure_mutex(mutex);
    if (!real) return 22;
    int rc = sceKernelLockLwMutex(real, 1, NULL);
    return (rc >= 0) ? 0 : 22;
}

int bionic_pthread_mutex_trylock(bionic_mutex_t *mutex) {
    SceKernelLwMutexWork *real = ensure_mutex(mutex);
    if (!real) return 22;
    int rc = sceKernelTryLockLwMutex(real, 1);
    return (rc >= 0) ? 0 : 16; /* EBUSY */
}

int bionic_pthread_mutex_unlock(bionic_mutex_t *mutex) {
    if (!mutex || !is_heap_ptr(mutex->value)) return 0;
    int rc = sceKernelUnlockLwMutex((SceKernelLwMutexWork *)(uintptr_t)mutex->value, 1);
    return (rc >= 0) ? 0 : 22;
}

int bionic_pthread_cond_init(bionic_cond_t *cond, const bionic_condattr_t *attr) {
    (void)attr;
    if (!cond) return 22;
    vita_cond_impl *impl = (vita_cond_impl *)calloc(1, sizeof(vita_cond_impl));
    if (!impl) return 12;
    cond->value = (uint32_t)(uintptr_t)impl;
    return 0;
}

int bionic_pthread_cond_destroy(bionic_cond_t *cond) {
    if (!cond || !is_heap_ptr(cond->value)) return 0;
    vita_cond_impl *impl = (vita_cond_impl *)(uintptr_t)cond->value;
    if (impl->created) {
        sceKernelDeleteLwCond(&impl->cond);
    }
    free(impl);
    cond->value = 0;
    return 0;
}

int bionic_pthread_cond_signal(bionic_cond_t *cond) {
    if (!cond || !is_heap_ptr(cond->value)) return 0;
    vita_cond_impl *impl = (vita_cond_impl *)(uintptr_t)cond->value;
    if (!__atomic_load_n(&impl->created, __ATOMIC_ACQUIRE)) return 0;
    return (sceKernelSignalLwCond(&impl->cond) >= 0) ? 0 : 22;
}

int bionic_pthread_cond_broadcast(bionic_cond_t *cond) {
    if (!cond || !is_heap_ptr(cond->value)) return 0;
    vita_cond_impl *impl = (vita_cond_impl *)(uintptr_t)cond->value;
    if (!__atomic_load_n(&impl->created, __ATOMIC_ACQUIRE)) return 0;
    return (sceKernelSignalLwCondAll(&impl->cond) >= 0) ? 0 : 22;
}

int bionic_pthread_cond_wait(bionic_cond_t *cond, bionic_mutex_t *mutex) {
    SceKernelLwMutexWork *rm = ensure_mutex(mutex);
    vita_cond_impl *impl = ensure_cond(cond, rm);
    if (!impl || !rm || !impl->created) return 22;
    int rc = sceKernelWaitLwCond(&impl->cond, NULL);
    return (rc >= 0) ? 0 : 22;
}

int bionic_pthread_cond_timedwait(bionic_cond_t *cond, bionic_mutex_t *mutex,
                                  const struct timespec *abstime) {
    if (!abstime) return bionic_pthread_cond_wait(cond, mutex);
    SceKernelLwMutexWork *rm = ensure_mutex(mutex);
    vita_cond_impl *impl = ensure_cond(cond, rm);
    if (!impl || !rm || !impl->created) return 22;
    uint64_t diff = abstime_diff_us(abstime);
    if (diff == 0) return 110; /* Bionic ETIMEDOUT */
    SceUInt to = (diff > 0x7fffffffULL) ? 0x7fffffffU : (SceUInt)diff;
    int rc = sceKernelWaitLwCond(&impl->cond, &to);
    return (rc >= 0) ? 0 : 110;
}

int bionic_pthread_once(bionic_once_t *once_control, void (*init_routine)(void)) {
    if (!once_control || !init_routine) return 22;
    if (__atomic_load_n(once_control, __ATOMIC_ACQUIRE) == 1) return 0;
    lock_init_mtx();
    if (*once_control == 0) {
        *once_control = 2;
        unlock_init_mtx();
        init_routine();
        __atomic_store_n(once_control, 1, __ATOMIC_RELEASE);
        return 0;
    }
    unlock_init_mtx();
    while (__atomic_load_n(once_control, __ATOMIC_ACQUIRE) != 1) {
        sceKernelDelayThread(100);
    }
    return 0;
}

int bionic_pthread_key_create(pthread_key_t *key, void (*destructor)(void *)) {
    int rc = pthread_key_create(key, destructor);
    return rc ? bionic_errno_from_newlib(rc) : 0;
}
int bionic_pthread_key_delete(pthread_key_t key) {
    int rc = pthread_key_delete(key);
    return rc ? bionic_errno_from_newlib(rc) : 0;
}
void *bionic_pthread_getspecific(pthread_key_t key) { return pthread_getspecific(key); }
int bionic_pthread_setspecific(pthread_key_t key, const void *value) {
    int rc = pthread_setspecific(key, value);
    return rc ? bionic_errno_from_newlib(rc) : 0;
}

int bionic_sem_init(bionic_sem_t *sem, int pshared, unsigned int value) {
    (void)pshared;
    if (!sem) { bionic_errno_set_bionic(22); return -1; }
    vita_sem_impl *s = (vita_sem_impl *)calloc(1, sizeof(vita_sem_impl));
    if (!s) { bionic_errno_set_bionic(12); return -1; }
    s->sema = sceKernelCreateSema("ng_sem", 0, (int)value, 0x7fffffff, NULL);
    if (s->sema < 0) {
        free(s);
        bionic_errno_set_bionic(12);
        return -1;
    }
    s->count = (int)value;
    sem->value = (uint32_t)(uintptr_t)s;
    return 0;
}

int bionic_sem_destroy(bionic_sem_t *sem) {
    vita_sem_impl *s = ensure_sem(sem);
    if (!s) return 0;
    sceKernelDeleteSema(s->sema);
    free(s);
    sem->value = 0;
    return 0;
}

int bionic_sem_wait(bionic_sem_t *sem) {
    vita_sem_impl *s = ensure_sem(sem);
    if (!s) { bionic_errno_set_bionic(22); return -1; }
    int rc = sceKernelWaitSema(s->sema, 1, NULL);
    if (rc >= 0) {
        __atomic_sub_fetch(&s->count, 1, __ATOMIC_RELAXED);
        return 0;
    }
    bionic_errno_set_bionic(4); /* EINTR */
    return -1;
}

int bionic_sem_trywait(bionic_sem_t *sem) {
    vita_sem_impl *s = ensure_sem(sem);
    if (!s) { bionic_errno_set_bionic(22); return -1; }
    int rc = sceKernelPollSema(s->sema, 1);
    if (rc >= 0) {
        __atomic_sub_fetch(&s->count, 1, __ATOMIC_RELAXED);
        return 0;
    }
    bionic_errno_set_bionic(11); /* EAGAIN */
    return -1;
}

int bionic_sem_post(bionic_sem_t *sem) {
    vita_sem_impl *s = ensure_sem(sem);
    if (!s) { bionic_errno_set_bionic(22); return -1; }
    __atomic_add_fetch(&s->count, 1, __ATOMIC_RELAXED);
    return (sceKernelSignalSema(s->sema, 1) >= 0) ? 0 : -1;
}

int bionic_sem_getvalue(bionic_sem_t *sem, int *sval) {
    vita_sem_impl *s = ensure_sem(sem);
    if (!s || !sval) { bionic_errno_set_bionic(22); return -1; }
    *sval = __atomic_load_n(&s->count, __ATOMIC_RELAXED);
    return 0;
}
