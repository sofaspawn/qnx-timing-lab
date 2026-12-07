#include "proto.h"
#include <ctype.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const unsigned char *p, *end;
    char *arena, *next;
} parser;
typedef struct {
    char *s;
    size_t n;
} string;
typedef struct {
    string text;
    int number;
    char kind;
} value;
static void space(parser *p) {
    while (p->p < p->end && strchr(" \t\r\n", *p->p) && *p->p)
        ++p->p;
}
static int take(parser *p, int c) {
    if (p->p == p->end || *p->p != c)
        return 0;
    ++p->p;
    return 1;
}
static int hex4(parser *p, unsigned *out) {
    *out = 0;
    for (int i = 0; i < 4; ++i) {
        if (p->p == p->end)
            return 0;
        int c = *p->p++;
        if (!isxdigit(c))
            return 0;
        *out = *out * 16 + (isdigit(c) ? c - '0' : tolower(c) - 'a' + 10);
    }
    return 1;
}
static int codepoint(parser *p, unsigned c) {
    if (c >= 0xd800 && c <= 0xdfff)
        return 0;
    if (c < 128)
        *p->next++ = (char)c;
    else {
        int shift = c < 2048 ? 6 : (c < 65536 ? 12 : 18);
        *p->next++ = (char)((shift == 6 ? 192 : (shift == 12 ? 224 : 240)) | (c >> shift));
        while (shift) {
            shift -= 6;
            *p->next++ = (char)(128 | ((c >> shift) & 63));
        }
    }
    return 1;
}
static int parse_string(parser *p, string *s) {
    if (!take(p, '"'))
        return 0;
    s->s = p->next;
    while (p->p < p->end && *p->p != '"') {
        unsigned c = *p->p++;
        if (c < 32)
            return 0;
        if (c == '\\') {
            if (p->p == p->end)
                return 0;
            c = *p->p++;
            const char *esc = "\"\\/bfnrt";
            const char *q = c ? strchr(esc, (int)c) : NULL;
            if (q)
                c = (unsigned char)"\"\\/\b\f\n\r\t"[q - esc];
            else if (c == 'u') {
                if (!hex4(p, &c))
                    return 0;
                if (c >= 0xd800 && c <= 0xdbff) {
                    unsigned low;
                    if (!take(p, '\\') || !take(p, 'u') || !hex4(p, &low) || low < 0xdc00 ||
                        low > 0xdfff)
                        return 0;
                    c = 65536 + (c - 0xd800) * 1024 + low - 0xdc00;
                }
            } else
                return 0;
        } else if (c >= 128) {
            int n = c < 224 ? 1 : (c < 240 ? 2 : 3);
            if (c < 194 || c > 244)
                return 0;
            c &= (1u << (6 - n)) - 1;
            for (int i = 0; i < n; ++i) {
                if (p->p == p->end || (*p->p & 192) != 128)
                    return 0;
                c = c * 64 + (*p->p++ & 63);
            }
            if ((n == 2 && c < 2048) || (n == 3 && c < 65536) || c > 0x10ffff)
                return 0;
        }
        if (!codepoint(p, c))
            return 0;
    }
    s->n = (size_t)(p->next - s->s);
    return take(p, '"');
}
static int literal(parser *p, const char *word) {
    size_t n = strlen(word);
    if ((size_t)(p->end - p->p) < n || memcmp(p->p, word, n))
        return 0;
    p->p += n;
    return 1;
}
static int number(parser *p, value *v) {
    int whole = !take(p, '-'), n = 0;
    if (!take(p, '0')) {
        if (p->p == p->end || !isdigit(*p->p))
            return 0;
        do {
            if (n <= 1000000)
                n = n * 10 + *p->p - '0';
            ++p->p;
        } while (p->p < p->end && isdigit(*p->p));
    }
    if (take(p, '.')) {
        whole = 0;
        if (p->p == p->end || !isdigit(*p->p))
            return 0;
        while (p->p < p->end && isdigit(*p->p))
            ++p->p;
    }
    if (take(p, 'E') || take(p, 'e')) {
        whole = 0;
        if (!take(p, '+'))
            take(p, '-');
        if (p->p == p->end || !isdigit(*p->p))
            return 0;
        while (p->p < p->end && isdigit(*p->p))
            ++p->p;
    }
    if (whole) {
        v->kind = 'i';
        v->number = n;
    }
    return 1;
}
static int equal(string s, const char *key) { return s.n == strlen(key) && !memcmp(s.s, key, s.n); }
enum { TYPE, TEST, PERIOD, PRIORITY, STRESS, DURATION, PI, FIELDS };
static const char *const fields[] = {"type",   "test",       "period_us", "priority",
                                     "stress", "duration_s", "pi"};
static int compare_keys(const void *a, const void *b) {
    const string *x = a, *y = b;
    if (x->n != y->n)
        return x->n < y->n ? -1 : 1;
    return memcmp(x->s, y->s, x->n);
}
static int parse_value(parser *p, unsigned depth, value *v);
static int object(parser *p, unsigned depth, value *top) {
    string *keys = NULL;
    size_t count = 0, capacity = 0;
    int ok = 0;
    space(p);
    if (take(p, '}'))
        return 1;
    do {
        space(p);
        if (count == capacity) {
            capacity = capacity ? 2 * capacity : 8;
            string *more = realloc(keys, capacity * sizeof *more);
            if (!more)
                goto done;
            keys = more;
        }
        string *key = &keys[count++];
        if (!parse_string(p, key))
            goto done;
        space(p);
        value v = {0};
        if (!take(p, ':') || !parse_value(p, depth + 1, &v))
            goto done;
        if (top)
            for (int i = 0; i < FIELDS; ++i)
                if (equal(*key, fields[i]))
                    top[i] = v;
        space(p);
    } while (take(p, ','));
    if (!take(p, '}'))
        goto done;
    qsort(keys, count, sizeof *keys, compare_keys);
    for (size_t i = 1; i < count; ++i)
        if (!compare_keys(&keys[i - 1], &keys[i]))
            goto done;
    ok = 1;
done:
    free(keys);
    return ok;
}
static int parse_value(parser *p, unsigned depth, value *v) {
    if (depth > 128)
        return 0;
    space(p);
    if (p->p == p->end)
        return 0;
    v->kind = 'x';
    switch (*p->p) {
    case '"':
        v->kind = 's';
        return parse_string(p, &v->text);
    case '{':
        ++p->p;
        return object(p, depth, NULL);
    case '[':
        ++p->p;
        space(p);
        if (take(p, ']'))
            return 1;
        do {
            value ignored = {0};
            if (!parse_value(p, depth + 1, &ignored))
                return 0;
            space(p);
        } while (take(p, ','));
        return take(p, ']');
    case 'n':
        return literal(p, "null");
    case 't':
        return literal(p, "true");
    case 'f':
        return literal(p, "false");
    default:
        return number(p, v);
    }
}
const char *test_name(test_kind test) {
    static const char *const names[] = {"jitter", "ipc", "inversion"};
    return names[test];
}
int proto_parse(const char *line, size_t length, run_config *out) {
    if (!length || length >= 65536)
        return BAD_FRAME;
    char *arena = malloc(length);
    if (!arena)
        return BAD_FRAME;
    parser p = {(const unsigned char *)line, (const unsigned char *)line + length, arena, arena};
    value f[FIELDS] = {0};
    int result = BAD_FRAME;
    space(&p);
    if (!take(&p, '{') || !object(&p, 0, f))
        goto done;
    space(&p);
    if (p.p != p.end || f[TYPE].kind != 's')
        goto done;
    if (equal(f[TYPE].text, "stop")) {
        result = COMMAND_STOP;
        goto done;
    }
    if (!equal(f[TYPE].text, "start"))
        goto done;
    result = BAD_CONFIG;
    if (f[TEST].kind != 's')
        goto done;
    int test;
    for (test = 0; test <= INVERSION; ++test)
        if (equal(f[TEST].text, test_name(test)))
            break;
    if (test > INVERSION)
        goto done;
    int lo[] = {1, 3, 0, 1}, hi[] = {1000000, 99, 3, 3600};
    for (int i = PERIOD; i <= DURATION; ++i)
        if (f[i].kind != 'i' || f[i].number < lo[i - PERIOD] || f[i].number > hi[i - PERIOD])
            goto done;
    bool pi = false;
    if (test != INVERSION && f[PI].kind)
        goto done;
    if (test == INVERSION) {
        if (f[PI].kind != 's')
            goto done;
        pi = equal(f[PI].text, "on");
        if (!pi && !equal(f[PI].text, "off"))
            goto done;
    }
    *out = (run_config){
        test, f[PERIOD].number, f[PRIORITY].number, f[STRESS].number, f[DURATION].number, pi};
    result = COMMAND_START;
done:
    free(arena);
    return result;
}

static void quoted(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
            fputc('\\', f);
        if (c < 32)
            fprintf(f, "\\u%04x", c);
        else
            fputc(c, f);
    }
    fputc('"', f);
}
static int finish(FILE *f) { return fputs("}\n", f) == EOF || fflush(f) || ferror(f) ? -1 : 0; }
int proto_error(FILE *f, const char *code, const char *message) {
    fputs("{\"type\":\"error\",\"code\":", f);
    quoted(f, code);
    fputs(",\"message\":", f);
    quoted(f, message);
    return finish(f);
}
int proto_hello(FILE *f, const plat_info_t *i) {
    fputs("{\"type\":\"hello\",\"protocol\":1,\"os\":", f);
    quoted(f, i->os);
    fputs(",\"arch\":", f);
    quoted(f, i->arch);
    fputs(",\"version\":", f);
    quoted(f, i->version);
    fputs(",\"preempt_rt\":", f);
    quoted(f, i->preempt_rt);
    fprintf(f, ",\"clock_hz\":%" PRIu64, i->clock_hz);
    return finish(f);
}
int proto_summary(FILE *f, const run_config *cfg, unsigned seq, uint64_t elapsed,
                  const histogram *h, const char *reason) {
    fprintf(f, "{\"type\":\"%s\",\"test\":\"%s\",\"elapsed_ns\":%" PRIu64,
            reason ? "result" : "window", test_name(cfg->test), elapsed);
    if (reason)
        fprintf(f, ",\"reason\":\"%s\",\"windows\":%u", reason, seq);
    else
        fprintf(f, ",\"seq\":%u", seq);
    fprintf(f, ",\"count\":%" PRIu64 ",\"misses\":%" PRIu64, h->count, h->misses);
    const char *keys[] = {"min", "p50", "p99", "p999", "p9999", "max"};
    uint64_t vals[] = {h->min,
                       hist_percentile(h, 5000),
                       hist_percentile(h, 9900),
                       hist_percentile(h, 9990),
                       hist_percentile(h, 9999),
                       h->max};
    for (unsigned i = 0; i < 6; i++) {
        fprintf(f, ",\"%s\":", keys[i]);
        if (h->count)
            fprintf(f, "%" PRIu64, vals[i]);
        else
            fputs("null", f);
    }
    fputs(",\"buckets\":[", f);
    int first = 1;
    for (unsigned i = 0; i < HIST_BUCKETS; i++)
        if (h->bins[i]) {
            fprintf(f, "%s[%" PRIu64 ",%" PRIu64 "]", first ? "" : ",", hist_upper(i), h->bins[i]);
            first = 0;
        }
    fputc(']', f);
    return finish(f);
}
