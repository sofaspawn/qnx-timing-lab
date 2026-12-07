#include "runner.h"
int test_jitter(measurement *m) {
    uint64_t period = (uint64_t)m->cfg.period_us * 1000;
    plat_timer_t *timer;
    int rc = plat_periodic_timer_create(&timer, plat_now_ns() + period, period);
    if (rc)
        return rc;
    while (measuring(m)) {
        uint64_t deadline, expirations;
        rc = plat_periodic_timer_wait(timer, &deadline, &expirations);
        if (rc)
            break;
        uint64_t at = plat_now_ns();
        record_sample(m, at, at > deadline ? at - deadline : 0, expirations - 1);
    }
    plat_periodic_timer_destroy(timer);
    return rc;
}
