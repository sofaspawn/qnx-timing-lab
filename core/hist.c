#include "hist.h"
static unsigned index_of(uint64_t x) {
    if (x < 8)
        return (unsigned)x;
    unsigned shift = 0;
    while ((x >> shift) >= 16)
        ++shift;
    return shift * 8 + (unsigned)(x >> shift);
}
uint64_t hist_upper(unsigned i) {
    if (i < 8)
        return i;
    unsigned shift = i / 8 - 1;
    return ((uint64_t)(9 + i % 8) << shift) - 1;
}
void hist_add(histogram *h, uint64_t x, uint64_t misses) {
    if (!h->count || x < h->min)
        h->min = x;
    if (!h->count || x > h->max)
        h->max = x;
    ++h->count;
    ++h->bins[index_of(x)];
    h->misses += misses;
}
void hist_merge(histogram *dst, const histogram *src) {
    if (!src->count)
        return;
    if (!dst->count || src->min < dst->min)
        dst->min = src->min;
    if (!dst->count || src->max > dst->max)
        dst->max = src->max;
    dst->count += src->count;
    dst->misses += src->misses;
    for (unsigned i = 0; i < HIST_BUCKETS; i++)
        dst->bins[i] += src->bins[i];
}
uint64_t hist_percentile(const histogram *h, unsigned p) {
    uint64_t rank = h->count / 10000 * p + (h->count % 10000 * p + 9999) / 10000;
    uint64_t seen = 0;
    for (unsigned i = 0; i < HIST_BUCKETS; i++) {
        seen += h->bins[i];
        if (seen >= rank) {
            uint64_t v = hist_upper(i);
            return v < h->max ? v : h->max;
        }
    }
    return h->max;
}
