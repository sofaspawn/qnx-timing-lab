# QNX Timing Lab

[![Linux verification](https://github.com/sofaspawn/qnx-timing-lab/actions/workflows/ci.yml/badge.svg)](https://github.com/sofaspawn/qnx-timing-lab/actions/workflows/ci.yml)

QNX Timing Lab (`qtl`) is a latency profiling and regression tool for QNX 8.0 and Linux. A small C agent measures periodic wake-up jitter, synchronous IPC round trips, and priority inversion. A Python host streams summaries, retains replayable runs, evaluates service-level objectives (SLOs), and generates a self-contained timing certificate.

## Run on Linux

Use a Linux target with a C11 compiler, POSIX threads, and permission to run FIFO threads. The Python host requires Python 3.10 or later and can run separately on Linux or macOS.

```sh
make linux test
python3 -m venv .venv
. .venv/bin/activate
python -m pip install '.[test]'
python -m pytest -q
sudo build/linux/qtl-agent --bind 127.0.0.1
```

In a second terminal, activate the environment and start the dashboard.

```sh
. .venv/bin/activate
qtl serve
```

Open http://127.0.0.1:8000. In a third terminal, record a session. The agent reports a platform error if it cannot obtain the requested real-time scheduling privileges.

```sh
. .venv/bin/activate
qtl run --target localhost --test jitter --stress 1 --duration-s 30
```

Use the JSONL path printed by the command for replay. The dashboard can also open stored runs with `qtl serve --runs-dir evidence/linux`.

```sh
run=$(ls -t runs/*.jsonl | head -1)
qtl check "$run" --slo slo/default.yaml
qtl report "$run" --output certificate.html
```

The supplied SLO file is an example policy, not a measured baseline. A check uses final run aggregates and passes when each configured percentile is at or below its limit. When a baseline is supplied, the inclusive ceiling is `baseline.p999 × (1 + tolerance_pct / 100)`. Results only make sense when test and sampling parameters (including inversion PI mode) match.

## Recorded Linux results

Each linked session ran for 30 seconds at stress level 1 on the same stock Linux KVM guest. These results describe one configuration. The [target configuration](evidence/linux/CONTEXT.md) records the kernel, host, agent revision and VM settings. The [jitter certificate](evidence/linux/certificate.html) can be opened offline.

| Session | Samples | p99.9 (ns) | Max (ns) |
|---|---:|---:|---:|
| [inversion (PI off)](evidence/linux/run-20261207T095922896686Z-inversion-pi-off.jsonl) | 226,610 | 294,911 | 1,156,743 |
| [inversion (PI on)](evidence/linux/run-20261207T095922896686Z-inversion-pi-on.jsonl) | 229,559 | 45,055 | 753,031 |
| [ipc](evidence/linux/run-20261207T095922896686Z-ipc.jsonl) | 3,279,059 | 40,959 | 3,043,295 |
| [jitter](evidence/linux/run-20261207T095922896686Z-jitter.jsonl) | 29,997 | 491,519 | 1,324,391 |

## Measurement model

- **Jitter:** lateness from the oldest scheduled periodic-timer deadline, floored at zero. Timer phase is preserved across overruns; additional expirations count as misses.
- **IPC:** time for a synchronous request and matching echo between peer threads. QNX is intended to use native messages; Linux uses a local socket pair.
- **Inversion:** high-priority mutex acquisition delay while a medium-priority worker competes with the low-priority lock holder. The participants use FIFO priorities and are pinned to one available CPU; PI-off and PI-on are separate runs.

Stress level 0–3 controls how many lower-priority CPU, memory-touching, and IPC workers run. Comparisons should record the kernel version, Linux PREEMPT_RT status, settings, and target context. QEMU measurements describe the guest together with its host.

## Architecture

The portable C core shares measurement logic across platform backends. OS-specific timer, scheduling, IPC, and mutex operations belong behind `core/platform.h`. The QNX backend supplies native message passing and pulse timers. The Linux backend uses a socket pair and absolute monotonic sleeps. The agent sends one NDJSON frame per TCP line and emits aggregate windows approximately every 250 ms; the host saves ordered frames so runs can be checked later.

## Build and validate on QNX 8.0

In a shell with the installed SDP 8.0 environment sourced, build with the `gcc_ntox86_64` variant for QEMU. The executable is written to `out/qnx-x86_64/qtl-agent`. For a provisioned AArch64 target, use `scripts/qnx_build.sh aarch64` (`gcc_ntoaarch64le`).

```sh
scripts/qnx_build.sh x86_64
```

See [QNX build and deployment notes](docs/QNX_NOTES.md) for the executable, image snippet and API references. Boot your configured QEMU image with `QTL_IMAGE_DIR=/path/to/image scripts/qemu_up.sh`, then start the deployed `qtl-agent` on its console. With the Python environment active on the host, run the following against the guest IP or forwarded port.

```sh
scripts/qnx_validate.sh HOST:7878
```

Validation saves the full jitter, IPC and paired inversion sessions plus a compact summary under `evidence/qnx/` after all four sessions complete. The QNX cross-build and target run still require a licensed SDP and a provisioned guest. Linux CI runs the portable tests. A full QNX CI job requires a runner provisioned with the SDP and QEMU.

## Where QNX is used

The [QNX backend](platform/qnx/platform_qnx.c) implements the [platform contract](core/platform.h) for timekeeping, pulse timers, thread affinity, FIFO scheduling, native IPC and mutex priority inheritance. The [IPC measurement](core/test_ipc.c) times a synchronous request and reply through that interface. The [image snippet](build/qnx/qnx.build) packages the cross-built executable.

## License

Apache-2.0. See [LICENSE](LICENSE).
