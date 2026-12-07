#define _GNU_SOURCE
#include "platform.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

struct plat_thread {
    pthread_t id;
};
struct plat_timer {
    uint64_t next, period;
};
struct plat_mutex {
    pthread_mutex_t lock;
};
struct plat_ipc {
    int fd[2];
};

int plat_info(plat_info_t *out) {
    static struct utsname u;
    if (uname(&u))
        return errno;
    const char *rt = "unknown";
    FILE *f = fopen("/sys/kernel/realtime", "r");
    if (f) {
        int c = fgetc(f);
        if (c == '1')
            rt = "yes";
        if (c == '0')
            rt = "no";
        fclose(f);
    }
    *out = (plat_info_t){"linux", u.machine, u.release, rt, 1000000000ULL};
    return 0;
}
uint64_t plat_now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + t.tv_nsec;
}
uint64_t plat_cycles(void) { return plat_now_ns(); }
int plat_set_rt_priority(int priority) {
    struct sched_param s = {.sched_priority = priority};
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &s);
}
int plat_first_allowed_cpu(unsigned *cpu) {
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof set, &set))
        return errno;
    for (unsigned i = 0; i < CPU_SETSIZE; i++)
        if (CPU_ISSET(i, &set)) {
            *cpu = i;
            return 0;
        }
    return ENODEV;
}
int plat_pin_current(unsigned cpu) {
    cpu_set_t set;
    if (cpu >= CPU_SETSIZE)
        return EINVAL;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return sched_setaffinity(0, sizeof set, &set) ? errno : 0;
}
static int create_thread(plat_thread_t **out, const pthread_attr_t *attr, void *(*entry)(void *),
                         void *arg) {
    plat_thread_t *t = malloc(sizeof *t);
    if (!t)
        return ENOMEM;
    int rc = pthread_create(&t->id, attr, entry, arg);
    if (rc)
        free(t);
    else
        *out = t;
    return rc;
}
int plat_thread_create(plat_thread_t **out, void *(*entry)(void *), void *arg) {
    return create_thread(out, NULL, entry, arg);
}
int plat_background_thread_create(plat_thread_t **out, void *(*entry)(void *), void *arg,
                                  int below_priority) {
    if (below_priority < 1)
        return EINVAL;
    pthread_attr_t attr;
    int rc = pthread_attr_init(&attr);
    if (rc)
        return rc;
    struct sched_param param = {.sched_priority = 0};
    rc = pthread_attr_setschedpolicy(&attr, SCHED_OTHER);
    if (!rc)
        rc = pthread_attr_setschedparam(&attr, &param);
    if (!rc)
        rc = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    if (!rc)
        rc = create_thread(out, &attr, entry, arg);
    pthread_attr_destroy(&attr);
    return rc;
}
int plat_thread_join(plat_thread_t *t) {
    int rc = pthread_join(t->id, NULL);
    if (!rc)
        free(t);
    return rc;
}
int plat_periodic_timer_create(plat_timer_t **out, uint64_t first, uint64_t period) {
    if (!period)
        return EINVAL;
    plat_timer_t *t = malloc(sizeof *t);
    if (!t)
        return ENOMEM;
    *t = (plat_timer_t){first, period};
    *out = t;
    return 0;
}
int plat_periodic_timer_wait(plat_timer_t *t, uint64_t *deadline, uint64_t *expirations) {
    struct timespec at = {(time_t)(t->next / 1000000000ULL), (long)(t->next % 1000000000ULL)};
    int rc;
    do {
        rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &at, NULL);
    } while (rc == EINTR);
    if (rc)
        return rc;
    *deadline = t->next;
    *expirations = 1 + (plat_now_ns() - t->next) / t->period;
    t->next += *expirations * t->period;
    return 0;
}
void plat_periodic_timer_destroy(plat_timer_t *t) { free(t); }
int plat_ipc_create(plat_ipc_t **out) {
    plat_ipc_t *p = malloc(sizeof *p);
    if (!p)
        return ENOMEM;
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, p->fd)) {
        int rc = errno;
        free(p);
        return rc;
    }
    *out = p;
    return 0;
}
static int token_io(int fd, uint32_t *token, bool send_token) {
    ssize_t n;
    do {
        n = send_token ? send(fd, token, sizeof *token, MSG_NOSIGNAL)
                       : recv(fd, token, sizeof *token, 0);
    } while (n < 0 && errno == EINTR);
    return n < 0 ? errno : ((size_t)n == sizeof *token ? 0 : EPIPE);
}
int plat_ipc_roundtrip(plat_ipc_t *p, uint32_t token, uint32_t *echo) {
    int rc = token_io(p->fd[0], &token, true);
    return rc ? rc : token_io(p->fd[0], echo, false);
}
int plat_ipc_receive(plat_ipc_t *p, uint32_t *token) { return token_io(p->fd[1], token, false); }
int plat_ipc_reply(plat_ipc_t *p, uint32_t token) { return token_io(p->fd[1], &token, true); }
int plat_ipc_shutdown(plat_ipc_t *p) {
    int rc = shutdown(p->fd[0], SHUT_RDWR) ? errno : 0;
    if (shutdown(p->fd[1], SHUT_RDWR) && !rc)
        rc = errno;
    return rc;
}
void plat_ipc_destroy(plat_ipc_t *p) {
    close(p->fd[0]);
    close(p->fd[1]);
    free(p);
}
int plat_mutex_init(plat_mutex_t **out, bool inherit) {
    plat_mutex_t *m = malloc(sizeof *m);
    if (!m)
        return ENOMEM;
    pthread_mutexattr_t attr;
    int rc = pthread_mutexattr_init(&attr);
    if (!rc) {
        rc = pthread_mutexattr_setprotocol(&attr,
                                           inherit ? PTHREAD_PRIO_INHERIT : PTHREAD_PRIO_NONE);
        if (!rc)
            rc = pthread_mutex_init(&m->lock, &attr);
        pthread_mutexattr_destroy(&attr);
    }
    if (rc)
        free(m);
    else
        *out = m;
    return rc;
}
int plat_mutex_lock(plat_mutex_t *m) { return pthread_mutex_lock(&m->lock); }
int plat_mutex_unlock(plat_mutex_t *m) { return pthread_mutex_unlock(&m->lock); }
void plat_mutex_destroy(plat_mutex_t *m) {
    pthread_mutex_destroy(&m->lock);
    free(m);
}
