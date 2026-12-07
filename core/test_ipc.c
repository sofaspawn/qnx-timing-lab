#include "runner.h"
#include <errno.h>
static void *echo_tokens(void *arg) {
    plat_ipc_t *p = arg;
    uint32_t token;
    while (!plat_ipc_receive(p, &token) && !plat_ipc_reply(p, token)) {
    }
    plat_ipc_shutdown(p);
    return NULL;
}
int test_ipc(measurement *m) {
    plat_ipc_t *p;
    int rc = plat_ipc_create(&p);
    if (rc)
        return rc;
    plat_thread_t *server;
    rc = plat_thread_create(&server, echo_tokens, p);
    if (!rc) {
        uint32_t token = 0, echo;
        while (measuring(m)) {
            ++token;
            uint64_t begin = plat_now_ns();
            rc = plat_ipc_roundtrip(p, token, &echo);
            uint64_t end = plat_now_ns();
            if (!rc && echo != token)
                rc = EPROTO;
            if (rc)
                break;
            record_sample(m, end, end - begin, 0);
        }
        plat_ipc_shutdown(p);
        plat_thread_join(server);
    }
    plat_ipc_destroy(p);
    return rc;
}
