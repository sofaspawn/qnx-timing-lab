# QNX Timing Lab

QTL measures latency under a specified load on QNX 8.0 and Linux. Both agents run the same C measurement loop. The Python host saves a replayable record, evaluates a service-level objective (SLO), and renders the result. QEMU results describe the guest and its host together.

| Test | One sample, in monotonic nanoseconds |
|---|---|
| jitter | Actual wake time minus the oldest scheduled timer deadline, floored at zero. Keep a fixed timer phase across overruns. Count each additional elapsed expiration as a missed wakeup. |
| ipc | Time from issuing a synchronous request until the matching echo arrives from a peer thread. QNX uses native messages and Linux uses a local socket pair. |
| inversion | Time the high-priority thread spends acquiring a mutex held by the low-priority thread while a medium-priority worker is runnable. Pin all three to the same available CPU and use FIFO priorities P, P−1 and P−2 for high, medium and low. Compare separate runs with identical bounded workloads and PI disabled/enabled. |

Stress level N starts N workers of each kind (CPU, memory touch, IPC traffic). Level zero starts none. Workers run below the measurement threads. Requested FIFO scheduling or affinity failures terminate the run with a diagnostic. Record kernel version, Linux PREEMPT_RT status, parameters and target context when publishing comparisons.

## Host commands

- `qtl run --target HOST[:PORT] --test jitter|ipc|inversion` streams windows and saves the session to a unique file under `runs/`. Options include `--period-us`, `--priority`, `--stress`, `--duration-s`, and inversion-only `--pi on|off`.
- `qtl serve` presents live and recorded runs from the run directory.
- `qtl check RUN.jsonl --slo slo/default.yaml [--baseline BASELINE.json]` evaluates a completed run. `qtl report RUN.jsonl --slo slo/default.yaml --output report.html` writes a self-contained timing certificate.
- `qtl compare LEFT.jsonl RIGHT.jsonl` displays both targets, measurement settings and distributions. Mixed suites group by test and keep PI modes separate across platforms.
- `qtl export RUN... --output dashboard.html` bundles validated completed sessions for offline replay.
- `qtl qnx-kit --arch x86_64|aarch64 --output kit.zip` packages the agent and its QNX 8.0 build and deployment files from the checkout.

## Verdict

Use the final aggregate for the selected test. Every configured percentile must be at or below its limit in nanoseconds. An optional baseline adds the inclusive ceiling `baseline.p999 × (1 + tolerance_pct / 100)`. Match test and sampling parameters including PI mode before applying a baseline. Exit 0 for pass, 1 for a breached limit, and 2 for invalid input, incompatible baseline, missing policy, empty, interrupted or failed runs. The supplied thresholds are editable example objectives. Measured baselines require target evidence.
