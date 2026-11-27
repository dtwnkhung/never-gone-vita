#ifndef NG_BIONIC_PTHREAD_H
#define NG_BIONIC_PTHREAD_H

#include <stddef.h>
#include <stdint.h>
#include <pthread.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint32_t value; } bionic_mutex_t;
typedef struct { uint32_t value; } bionic_cond_t;
typedef struct { uint32_t value; } bionic_sem_t;
typedef struct {
    uint32_t flags;
    void    *stack_base;
    size_t   stack_size;
    size_t   guard_size;
    int32_t  sched_policy;
    int32_t  sched_priority;
} bionic_pthread_attr_t;
typedef uint32_t bionic_mutexattr_t;
typedef uint32_t bionic_condattr_t;
typedef int32_t  bionic_once_t;

int       bionic_pthread_create(pthread_t *thread, const bionic_pthread_attr_t *attr, void *(*start)(void *), void *arg);
void      bionic_pthread_exit(void *retval);
int       bionic_pthread_join(pthread_t thread, void **retval);
int       bionic_pthread_detach(pthread_t thread);
pthread_t bionic_pthread_self(void);
int       bionic_pthread_equal(pthread_t t1, pthread_t t2);

int bionic_pthread_attr_init(bionic_pthread_attr_t *attr);
int bionic_pthread_attr_destroy(bionic_pthread_attr_t *attr);
int bionic_pthread_attr_setdetachstate(bionic_pthread_attr_t *attr, int state);
int bionic_pthread_attr_setstacksize(bionic_pthread_attr_t *attr, size_t stacksize);

int bionic_pthread_mutexattr_init(bionic_mutexattr_t *attr);
int bionic_pthread_mutexattr_destroy(bionic_mutexattr_t *attr);
int bionic_pthread_mutexattr_settype(bionic_mutexattr_t *attr, int type);
int bionic_pthread_mutex_init(bionic_mutex_t *mutex, const bionic_mutexattr_t *attr);
int bionic_pthread_mutex_destroy(bionic_mutex_t *mutex);
int bionic_pthread_mutex_lock(bionic_mutex_t *mutex);
int bionic_pthread_mutex_trylock(bionic_mutex_t *mutex);
int bionic_pthread_mutex_unlock(bionic_mutex_t *mutex);

int bionic_pthread_cond_init(bionic_cond_t *cond, const bionic_condattr_t *attr);
int bionic_pthread_cond_destroy(bionic_cond_t *cond);
int bionic_pthread_cond_signal(bionic_cond_t *cond);
int bionic_pthread_cond_broadcast(bionic_cond_t *cond);
int bionic_pthread_cond_wait(bionic_cond_t *cond, bionic_mutex_t *mutex);
int bionic_pthread_cond_timedwait(bionic_cond_t *cond, bionic_mutex_t *mutex, const struct timespec *abstime);

int   bionic_pthread_once(bionic_once_t *once_control, void (*init_routine)(void));
int   bionic_pthread_key_create(pthread_key_t *key, void (*destructor)(void *));
int   bionic_pthread_key_delete(pthread_key_t key);
void *bionic_pthread_getspecific(pthread_key_t key);
int   bionic_pthread_setspecific(pthread_key_t key, const void *value);

int bionic_sem_init(bionic_sem_t *sem, int pshared, unsigned int value);
int bionic_sem_destroy(bionic_sem_t *sem);
int bionic_sem_wait(bionic_sem_t *sem);
int bionic_sem_trywait(bionic_sem_t *sem);
int bionic_sem_post(bionic_sem_t *sem);
int bionic_sem_getvalue(bionic_sem_t *sem, int *sval);

#ifdef __cplusplus
}
#endif

#endif /* NG_BIONIC_PTHREAD_H */
