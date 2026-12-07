#include "runner.h"
#include <errno.h>
#include <string.h>
#define WINDOW_NS 250000000ULL
bool measuring(measurement *m) { return !atomic_load(&m->stop) && plat_now_ns() < m->end; }
void record_sample(measurement *m, uint64_t at, uint64_t value, uint64_t misses) {
    pthread_mutex_lock(&m->lock);
    if (at <= m->sample_cutoff)
        hist_add(&m->window, value, misses);
    pthread_mutex_unlock(&m->lock);
}
static void *measure(void *arg) {
    measurement *m = arg;
    m->operation = "set FIFO priority";
    m->error = plat_set_rt_priority(m->cfg.priority);
    if (!m->error) {
        m->operation = test_name(m->cfg.test);
        switch (m->cfg.test) {
        case JITTER:
            m->error = test_jitter(m);
            break;
        case IPC:
            m->error = test_ipc(m);
            break;
        case INVERSION:
            m->error = test_inversion(m);
            break;
        }
    }
    atomic_store(&m->done, true);
    return NULL;
}
static void diagnostic(FILE *out, const char *operation, int rc) {
    char msg[256];
    snprintf(msg, sizeof msg, "%s: %s", operation, strerror(rc));
    proto_error(out, "platform", msg);
}
static int emit_window(FILE *out, measurement *m, histogram *total, unsigned seq,
                       uint64_t elapsed) {
    histogram snapshot;
    pthread_mutex_lock(&m->lock);
    snapshot = m->window;
    memset(&m->window, 0, sizeof m->window);
    pthread_mutex_unlock(&m->lock);
    hist_merge(total, &snapshot);
    return proto_summary(out, &m->cfg, seq, elapsed, &snapshot, NULL);
}
void run_measurement(FILE *out, const run_config *cfg, int (*control)(void *, int), void *arg) {
    stress_group *stress;
    int lowest = cfg->priority - (cfg->test == INVERSION ? 2 : 0);
    int rc = stress_start(&stress, cfg->stress, lowest);
    if (rc) {
        diagnostic(out, "start stress workers", rc);
        return;
    }
    measurement m = {.cfg = *cfg};
    rc = pthread_mutex_init(&m.lock, NULL);
    if (rc) {
        diagnostic(out, "initialize histogram lock", rc);
        stress_stop(stress);
        return;
    }
    m.start = plat_now_ns();
    m.end = m.start + (uint64_t)cfg->duration_s * 1000000000ULL;
    m.sample_cutoff = m.end;
    plat_thread_t *worker;
    rc = plat_thread_create(&worker, measure, &m);
    if (rc)
        diagnostic(out, "create measurement thread", rc);
    else {
        histogram total = {0};
        unsigned seq = 0;
        uint64_t next = m.start + WINDOW_NS, now = m.start, last = 0;
        int signal = 0, load_error = 0;
        while (!atomic_load(&m.done)) {
            now = plat_now_ns();
            if (now >= m.end || (load_error = stress_error(stress)))
                break;
            if (now >= next) {
                last = now - m.start;
                if (emit_window(out, &m, &total, seq++, last)) {
                    signal = -2;
                    break;
                }
                next = now + WINDOW_NS;
            }
            uint64_t until = next < m.end ? next : m.end;
            int timeout = (int)((until - now + 999999) / 1000000);
            signal = control(arg, timeout < 20 ? timeout : 20);
            if (signal)
                break;
        }
        pthread_mutex_lock(&m.lock);
        now = plat_now_ns();
        if (now < m.end)
            m.sample_cutoff = now;
        atomic_store(&m.stop, true);
        pthread_mutex_unlock(&m.lock);
        plat_thread_join(worker);
        if (!load_error)
            load_error = stress_error(stress);
        if (signal == -1)
            proto_error(out, "protocol", "expected a single stop frame");
        else if (signal != -2) {
            if (load_error)
                diagnostic(out, "stress worker", load_error);
            else if (m.error)
                diagnostic(out, m.operation, m.error);
            else {
                uint64_t elapsed = (now < m.end ? now : m.end) - m.start;
                if (elapsed > last || m.window.count || !seq) {
                    rc = emit_window(out, &m, &total, seq++, elapsed);
                }
                if (!rc)
                    proto_summary(out, cfg, seq, elapsed, &total, signal ? "stopped" : "completed");
            }
        }
    }
    stress_stop(stress);
    pthread_mutex_destroy(&m.lock);
}
