#ifndef QTL_PROTO_H
#define QTL_PROTO_H
#include "hist.h"
#include "platform.h"
#include <stdio.h>
typedef enum { JITTER, IPC, INVERSION } test_kind;
typedef struct {
    test_kind test;
    int period_us, priority, stress, duration_s;
    bool pi;
} run_config;
enum { COMMAND_START, COMMAND_STOP, BAD_FRAME, BAD_CONFIG };
int proto_parse(const char *line, size_t length, run_config *out);
const char *test_name(test_kind test);
int proto_hello(FILE *out, const plat_info_t *info);
int proto_error(FILE *out, const char *code, const char *message);
int proto_summary(FILE *out, const run_config *cfg, unsigned seq, uint64_t elapsed,
                  const histogram *h, const char *reason);
#endif
