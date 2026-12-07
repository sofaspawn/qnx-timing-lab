#ifndef QTL_RUNNER_H
#define QTL_RUNNER_H
#include "proto.h"
#include <pthread.h>
#include <stdatomic.h>
typedef struct {
    run_config cfg;
    uint64_t start, end, sample_cutoff;
    atomic_bool stop, done;
    pthread_mutex_t lock;
    histogram window;
    int error;
    const char *operation;
} measurement;
bool measuring(measurement *m);
void record_sample(measurement *m, uint64_t at, uint64_t value, uint64_t misses);
int test_jitter(measurement *m);
int test_ipc(measurement *m);
int test_inversion(measurement *m);
typedef struct stress_group stress_group;
int stress_start(stress_group **out, int level, int below_priority);
int stress_error(stress_group *g);
void stress_stop(stress_group *g);
/* control waits up to timeout_ms; 0 = continue, 1 = stop, -1 = bad frame, -2 = EOF */
void run_measurement(FILE *out, const run_config *cfg, int (*control)(void *, int), void *arg);
#endif
