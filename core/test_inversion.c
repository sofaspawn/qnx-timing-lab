#include "runner.h"
#include <errno.h>
#include <semaphore.h>
/* The high thread orchestrates each trial on the shared CPU. Low confirms
 * ownership before high releases both competitors and blocks on the mutex. */
enum gate { LOW_START, HELD, LOW_WORK, MED_WORK, MED_DONE, LOW_READY, MED_READY, GATES };
typedef struct {
    sem_t gate[GATES];
    plat_mutex_t *mutex;
    unsigned cpu;
    int high, low_error, med_error;
    atomic_bool quit;
} trial;
static void wait_gate(sem_t *s) {
    while (sem_wait(s) && errno == EINTR) {
    }
}
static int setup(trial *t, int priority) {
    int rc = plat_pin_current(t->cpu);
    return rc ? rc : plat_set_rt_priority(priority);
}
static void work(unsigned iterations) {
    volatile unsigned n = 1;
    for (unsigned i = 0; i < iterations; i++)
        n = n * 1664525u + 1013904223u;
}
static void *low_thread(void *arg) {
    trial *t = arg;
    t->low_error = setup(t, t->high - 2);
    sem_post(&t->gate[LOW_READY]);
    if (t->low_error)
        return NULL;
    for (;;) {
        wait_gate(&t->gate[LOW_START]);
        if (atomic_load(&t->quit))
            break;
        t->low_error = plat_mutex_lock(t->mutex);
        sem_post(&t->gate[HELD]);
        if (t->low_error)
            break;
        wait_gate(&t->gate[LOW_WORK]);
        work(10000);
        plat_mutex_unlock(t->mutex);
    }
    return NULL;
}
static void *medium_thread(void *arg) {
    trial *t = arg;
    t->med_error = setup(t, t->high - 1);
    sem_post(&t->gate[MED_READY]);
    if (t->med_error)
        return NULL;
    for (;;) {
        wait_gate(&t->gate[MED_WORK]);
        if (atomic_load(&t->quit))
            break;
        work(100000);
        sem_post(&t->gate[MED_DONE]);
    }
    return NULL;
}
int test_inversion(measurement *m) {
    trial t = {.high = m->cfg.priority};
    int rc = plat_first_allowed_cpu(&t.cpu);
    if (!rc)
        rc = plat_pin_current(t.cpu);
    if (!rc)
        rc = plat_mutex_init(&t.mutex, m->cfg.pi);
    if (rc)
        return rc;
    int initialized = 0;
    for (; initialized < GATES; initialized++) {
        if (sem_init(&t.gate[initialized], 0, 0)) {
            rc = errno;
            break;
        }
    }
    plat_thread_t *low = NULL, *medium = NULL;
    if (!rc)
        rc = plat_thread_create(&low, low_thread, &t);
    if (!rc) {
        wait_gate(&t.gate[LOW_READY]);
        rc = t.low_error;
    }
    if (!rc)
        rc = plat_thread_create(&medium, medium_thread, &t);
    if (!rc) {
        wait_gate(&t.gate[MED_READY]);
        rc = t.med_error;
    }
    while (!rc && measuring(m)) {
        sem_post(&t.gate[LOW_START]);
        wait_gate(&t.gate[HELD]);
        if ((rc = t.low_error))
            break;
        sem_post(&t.gate[MED_WORK]);
        sem_post(&t.gate[LOW_WORK]);
        uint64_t begin = plat_now_ns();
        rc = plat_mutex_lock(t.mutex);
        uint64_t end = plat_now_ns();
        if (!rc) {
            rc = plat_mutex_unlock(t.mutex);
            if (!rc)
                record_sample(m, end, end - begin, 0);
        }
        wait_gate(&t.gate[MED_DONE]);
    }
    atomic_store(&t.quit, true);
    if (low) {
        sem_post(&t.gate[LOW_START]);
        plat_thread_join(low);
    }
    if (medium) {
        sem_post(&t.gate[MED_WORK]);
        plat_thread_join(medium);
    }
    while (initialized)
        sem_destroy(&t.gate[--initialized]);
    plat_mutex_destroy(t.mutex);
    return rc;
}
