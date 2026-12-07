#ifndef QTL_HIST_H
#define QTL_HIST_H
#include <stdint.h>
#define HIST_BUCKETS 496
typedef struct {
    uint64_t bins[HIST_BUCKETS], count, misses, min, max;
} histogram;
void hist_add(histogram *h, uint64_t value, uint64_t misses);
void hist_merge(histogram *dst, const histogram *src);
uint64_t hist_upper(unsigned index);
uint64_t hist_percentile(const histogram *h, unsigned ten_thousandths);
#endif
