#include "hist.h"
#include "platform.h"
#include "proto.h"
#include "runner.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_histogram(void) {
    histogram boundaries = {0};
    uint64_t lower = 0;
    for (unsigned i = 0; i < HIST_BUCKETS; ++i) {
        uint64_t upper = hist_upper(i);
        assert(lower <= upper);
        hist_add(&boundaries, lower, 0);
        hist_add(&boundaries, upper, 1);
        assert(boundaries.bins[i] == 2);
        lower = upper + 1;
    }
    assert(hist_upper(HIST_BUCKETS - 1) == UINT64_MAX);
    assert(boundaries.min == 0 && boundaries.max == UINT64_MAX);
    assert(boundaries.misses == HIST_BUCKETS);

    histogram a = {0}, b = {0};
    for (unsigned i = 0; i < 99; ++i)
        hist_add(&a, 32, 0);
    assert(hist_percentile(&a, 5000) == 32);
    hist_add(&b, 200, 3);
    hist_merge(&a, &b);
    assert(a.count == 100 && a.misses == 3 && a.max == 200);
    assert(hist_percentile(&a, 9900) == 35);
    assert(hist_percentile(&a, 9990) == 200);
}

static int parse(const char *text, run_config *cfg) { return proto_parse(text, strlen(text), cfg); }

static void test_sample_cutoff(void) {
    measurement m = {.sample_cutoff = 100};
    assert(pthread_mutex_init(&m.lock, NULL) == 0);
    atomic_store(&m.stop, true);
    /* A finished sample can be waiting for the lock when stop arrives. */
    record_sample(&m, 100, 17, 2);
    record_sample(&m, 101, 22, 0);
    assert(m.window.count == 1 && m.window.max == 17 && m.window.misses == 2);
    pthread_mutex_destroy(&m.lock);
}

static void test_protocol(void) {
    run_config cfg;
    assert(parse("{\"type\":\"start\",\"test\":\"inversion\",\"period_us\":1000,"
                 "\"priority\":50,\"duration_s\":1,\"stress\":3,\"pi\":\"off\","
                 "\"extra\":[{},false,1.5]}",
                 &cfg) == COMMAND_START);
    assert(cfg.test == INVERSION && !cfg.pi && cfg.period_us == 1000);
    assert(cfg.priority == 50 && cfg.stress == 3 && cfg.duration_s == 1);
    assert(parse("{\"type\":\"stop\"}", &cfg) == COMMAND_STOP);
    assert(parse("{\"type\":\"stop\",\"t\\u0079pe\":\"stop\"}", &cfg) == BAD_FRAME);
    assert(parse("{\"type\":\"stop\"}[]", &cfg) == BAD_FRAME);
    assert(parse("{\"type\":\"start\",\"stress\":4}", &cfg) == BAD_CONFIG);

    FILE *stream = tmpfile();
    assert(stream);
    histogram h = {0};
    assert(proto_summary(stream, &cfg, 0, 42, &h, NULL) == 0);
    hist_add(&h, 32, 0);
    assert(proto_summary(stream, &cfg, 1, 84, &h, "completed") == 0);
    rewind(stream);
    char line[1024];
    assert(fgets(line, sizeof line, stream));
    assert(strstr(line, "\"p99\":null") && strstr(line, "\"buckets\":[]}\n"));
    assert(fgets(line, sizeof line, stream));
    assert(strstr(line, "\"reason\":\"completed\"") && strstr(line, "\"windows\":1"));
    assert(strstr(line, "\"p99\":32") && strstr(line, "\"buckets\":[[35,1]]}\n"));
    fclose(stream);
}

static void *echo(void *arg) {
    plat_ipc_t *ipc = arg;
    uint32_t token;
    assert(plat_ipc_receive(ipc, &token) == 0);
    assert(plat_ipc_reply(ipc, token) == 0);
    assert(plat_ipc_receive(ipc, &token) != 0);
    return NULL;
}

static void test_platform(void) {
    plat_info_t info;
    assert(plat_info(&info) == 0 && info.clock_hz && strcmp(info.os, "linux") == 0);
    const uint64_t period = 1000000;
    uint64_t first = plat_now_ns() - 3 * period;
    plat_timer_t *timer;
    assert(plat_periodic_timer_create(&timer, first, period) == 0);
    uint64_t deadline, expirations;
    assert(plat_periodic_timer_wait(timer, &deadline, &expirations) == 0);
    assert(deadline == first && expirations >= 4);
    uint64_t next = deadline + expirations * period;
    assert(plat_periodic_timer_wait(timer, &deadline, &expirations) == 0);
    assert(deadline == next && expirations >= 1);
    plat_periodic_timer_destroy(timer);

    plat_ipc_t *ipc;
    plat_thread_t *peer;
    uint32_t token;
    assert(plat_ipc_create(&ipc) == 0);
    assert(plat_thread_create(&peer, echo, ipc) == 0);
    assert(plat_ipc_roundtrip(ipc, 0xabcd, &token) == 0 && token == 0xabcd);
    assert(plat_ipc_shutdown(ipc) == 0);
    assert(plat_thread_join(peer) == 0);
    assert(plat_ipc_roundtrip(ipc, 0, &token) != 0);
    plat_ipc_destroy(ipc);
    for (int inherit = 0; inherit <= 1; ++inherit) {
        plat_mutex_t *mutex;
        assert(plat_mutex_init(&mutex, inherit) == 0);
        assert(plat_mutex_lock(mutex) == 0 && plat_mutex_unlock(mutex) == 0);
        plat_mutex_destroy(mutex);
    }
}

int main(void) {
    test_histogram();
    test_sample_cutoff();
    test_protocol();
    test_platform();
    puts("C histogram, protocol, and Linux platform tests passed");
    return 0;
}
