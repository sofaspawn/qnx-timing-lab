#include "runner.h"
#include <errno.h>
#include <stdlib.h>
typedef struct {
    atomic_bool *stop;
    plat_thread_t *thread, *peer;
    plat_ipc_t *ipc;
    unsigned char *memory;
    int kind;
    atomic_int *error;
} worker;
struct stress_group {
    atomic_bool stop;
    atomic_int error;
    worker workers[9];
};
int stress_error(stress_group *g) { return atomic_load(&g->error); }
static void *peer(void *arg) {
    worker *w = arg;
    uint32_t token;
    while (!plat_ipc_receive(w->ipc, &token) && !plat_ipc_reply(w->ipc, token)) {
    }
    plat_ipc_shutdown(w->ipc);
    return NULL;
}
static void *load(void *arg) {
    worker *w = arg;
    volatile unsigned n = 1;
    uint32_t token = 0;
    while (!atomic_load(w->stop)) {
        if (w->kind == 0) {
            for (int i = 0; i < 4096; i++)
                n = n * 1664525u + 1013904223u;
        } else if (w->kind == 1) {
            volatile unsigned char *mem = w->memory;
            for (size_t i = 0; i < 1024 * 1024; i += 64)
                ++mem[i];
        } else {
            uint32_t echo;
            int rc = plat_ipc_roundtrip(w->ipc, ++token, &echo);
            if (rc || echo != token) {
                if (!atomic_load(w->stop))
                    atomic_store(w->error, rc ? rc : EPROTO);
                break;
            }
        }
    }
    return NULL;
}
void stress_stop(stress_group *g) {
    atomic_store(&g->stop, true);
    for (unsigned i = 0; i < 9; i++) {
        worker *w = &g->workers[i];
        if (w->ipc)
            plat_ipc_shutdown(w->ipc);
        if (w->thread)
            plat_thread_join(w->thread);
        if (w->peer)
            plat_thread_join(w->peer);
        if (w->ipc)
            plat_ipc_destroy(w->ipc);
        free(w->memory);
    }
    free(g);
}
int stress_start(stress_group **out, int level, int below_priority) {
    stress_group *g = calloc(1, sizeof *g);
    if (!g)
        return ENOMEM;
    atomic_init(&g->stop, false);
    atomic_init(&g->error, 0);
    for (int i = 0; i < 3 * level; i++) {
        worker *w = &g->workers[i];
        w->kind = i % 3;
        w->stop = &g->stop;
        w->error = &g->error;
        int rc = 0;
        if (w->kind == 1) {
            w->memory = calloc(1024 * 1024, 1);
            if (!w->memory)
                rc = ENOMEM;
        } else if (w->kind == 2) {
            rc = plat_ipc_create(&w->ipc);
            if (!rc)
                rc = plat_background_thread_create(&w->peer, peer, w, below_priority);
        }
        if (!rc)
            rc = plat_background_thread_create(&w->thread, load, w, below_priority);
        if (rc) {
            stress_stop(g);
            return rc;
        }
    }
    *out = g;
    return 0;
}
