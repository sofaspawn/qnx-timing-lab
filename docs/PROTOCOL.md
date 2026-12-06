# QTL wire protocol v1

Use TCP port 7878. Each frame is one UTF-8 JSON object followed by LF, at most 64 KiB including LF. Reject duplicate keys, malformed frames and missing required fields. Ignore unknown fields in v1. Field names are case-sensitive. Times and counters are nonnegative JSON integers. Each connection carries one run.

1. Agent sends `hello` immediately. The host checks protocol version.
2. Host sends `start`. The agent streams `window` frames approximately every 250 ms of monotonic time. Assign each completed sample to exactly one window.
3. Duration expiry or host `stop` flushes the last partial window and sends one aggregate `result`, then the agent closes. A fatal protocol, configuration or measurement failure instead sends one `error` and closes. EOF before a terminal frame marks an incomplete run.

| type | Required fields beyond type |
|---|---|
| hello | `protocol` = 1, `os` (qnx/linux), `arch`, `version` (OS release), `clock_hz` (positive tick frequency), `preempt_rt` (yes/no/unknown/na). Text fields are strings. |
| start | `test` (jitter/ipc/inversion), `period_us` (1–1000000), `priority` (3–99, target must support it), `stress` (0–3), `duration_s` (1–3600). Only inversion requires `pi` (on/off string). |
| window | `test`, `seq` (consecutive from 0), `elapsed_ns` (end since start), and summary fields below. |
| result | `test`, `reason` (completed/stopped), `elapsed_ns`, `windows` (number of emitted windows), and summary fields over the entire run. |
| stop | No additional fields. Valid during an active run. |
| error | `code` (protocol/config/platform/internal), `message` (diagnostic string). |

The host supplies all start parameters. CLI defaults are jitter, 1000 µs, priority 50, stress 0, duration 30 s and PI on for inversion. Period controls the jitter timer. IPC and inversion repeat as soon as each iteration finishes.

## Summary fields

`count` counts completed samples. `min` and `max` are exact. `p50`, `p99`, `p999` and `p9999` represent 50%, 99%, 99.9% and 99.99%. `misses` counts skipped timer expirations for jitter and is zero for other tests. For an empty window, emit zero counts, empty buckets and null extrema and percentiles.

`buckets` is an ascending sparse array of pairs `[inclusive_upper_ns, count]` with positive counts summing to `count`. Values 0 through 7 have individual buckets. For each subsequent interval from 2^k through 2^(k+1)−1, use eight equal-width buckets. The percentile is the upper bound of the first bucket reaching nearest rank ceil(p × count), clamped to the observed maximum. Merge bucket counts before computing final percentiles. The final count and misses equal the sums across windows.

## Replay

Save the ordered wire frames, including outbound start and any stop, as plain NDJSON. Flush each full frame for live readers. Readers tailing a file wait for LF. A saved run preserves the identity, actual request and terminal status needed for offline checks.
