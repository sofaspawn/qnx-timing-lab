# QNX Timing Lab

[![Linux verification](https://github.com/sofaspawn/qnx-timing-lab/actions/workflows/ci.yml/badge.svg)](https://github.com/sofaspawn/qnx-timing-lab/actions/workflows/ci.yml)

QNX Timing Lab (`qtl`) is a latency profiling and regression tool for QNX 8.0 and Linux. A small C agent measures periodic wake-up jitter, synchronous IPC round trips, and priority inversion. A Python host streams summaries, retains replayable runs, evaluates service-level objectives (SLOs), and generates a self-contained timing certificate.

**[Download the offline dashboard](https://raw.githubusercontent.com/sofaspawn/qnx-timing-lab/main/evidence/linux/dashboard.html)** and open the saved HTML in a browser. If you see source text, use **Save link as**. The [dashboard](evidence/linux/dashboard.html) includes all four Linux recordings. No server or target is required.

[Watch the host walkthrough](evidence/linux/walkthrough.mp4) · [Try the codelab](docs/TUTORIAL.md)

![Offline replay of the Linux timing measurements](evidence/linux/dashboard.png)

**Verification status** — Linux measurements and host replay are available. The QNX 8.0 cross-build and target run remain unverified.

## Replay the demo on Linux or macOS

Use Python 3.10 or later. From a fresh checkout, run the following commands.

```sh
git clone https://github.com/sofaspawn/qnx-timing-lab.git
cd qnx-timing-lab
python3 -m venv .venv
. .venv/bin/activate
python -m pip install .
scripts/demo_run.sh
```

Open `out/demo/dashboard.html` and `out/demo/certificate.html`. The final `FAIL baseline` is intentional. The demo halves a temporary reference to verify that a regression is caught. The [short codelab](docs/TUTORIAL.md) explains the results.

To reproduce individual artifacts, use the recorded [agent revision](evidence/linux/CONTEXT.md) for these traces. The wire protocol does not provide a commit, so omit `--agent-commit` if the build is unknown.

```sh
qtl export evidence/linux/*.jsonl --output dashboard.html
qtl compare evidence/linux/*inversion*.jsonl
qtl check evidence/linux/*jitter*.jsonl --slo slo/default.yaml --baseline baselines/linux-stock.json
qtl report evidence/linux/*jitter*.jsonl --output certificate.html --agent-commit 675d9088526ec4c5d1a94f93b8bfb01427d3ce56
```

## Prepare a QNX 8.0 agent on the host

The demo also builds `out/demo/qnx-x86_64.zip`. Create either source kit from the checkout without installing the SDK.

```sh
mkdir -p out/demo
qtl qnx-kit --arch x86_64 --output out/demo/qnx-x86_64.zip
qtl qnx-kit --arch aarch64 --output out/demo/qnx-aarch64.zip
```

Each ZIP contains the C sources, QNX backend, architecture-specific default Make target, IFS include, validation scripts and a SHA-256 manifest. Extract into an empty directory. On Linux, run `sha256sum -c SHA256SUMS` and `make -n` there to inspect the handoff. Compiling requires the licensed SDP. The package contains no vendor binaries or guest image.

## Optional live run on Linux

Use a Linux target with a C11 compiler, POSIX threads, and permission to run FIFO threads. In the environment above, build and test the agent and host.

```sh
make linux test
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

Each linked session ran for 30 seconds at stress level 1 on the same x86-64 KVM guest. The [target configuration](evidence/linux/CONTEXT.md) identifies stock Linux 6.18.65-1-lts without PREEMPT_RT. The runtime probe returned `unknown` because the guest lacked the sysfs flag. Host load was uncontrolled. See the [summary](evidence/linux/summary.txt) and [offline jitter certificate](evidence/linux/certificate.html).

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

```text
Target                                      Host
core/ tests → core/platform.h               qtl run → runs/*.jsonl
                ├─ platform/linux/             ↑           ├─ check / compare
                └─ platform/qnx/               │           ├─ report / export
agent/main.c ───── NDJSON over TCP 7878 ───────┘           └─ serve → WebSocket → browser
```

The portable C core shares measurement logic across platform backends. OS-specific timer, scheduling, IPC, and mutex operations belong behind `core/platform.h`. The QNX backend supplies native message passing and pulse timers. The Linux backend uses a socket pair and absolute monotonic sleeps. The agent sends one NDJSON frame per TCP line and emits aggregate windows approximately every 250 ms; the host saves ordered frames so runs can be checked later.

## Optional build and validation on QNX 8.0

In a shell with the installed SDP 8.0 environment sourced, build with the `gcc_ntox86_64` variant for QEMU. The executable is written to `out/qnx-x86_64/qtl-agent`. For a provisioned AArch64 target, use `scripts/qnx_build.sh aarch64` (`gcc_ntoaarch64le`).

```sh
scripts/qnx_build.sh x86_64
```

On a provisioned runner, [configure the image startup and teardown hooks](docs/QNX_NOTES.md#unattended-qemu-validation). With the Python environment active, the following command builds, boots, captures measurements and stops the guest automatically.

```sh
scripts/qnx_ci.sh
```

Validation saves the full jitter, IPC and paired inversion sessions plus a compact summary under `evidence/qnx/` after all four sessions complete. Linux CI runs the portable tests. See [QNX notes](docs/QNX_NOTES.md) for opt-in CI on a self-hosted runner with a licensed SDP and QEMU.

## Where QNX is used

The [QNX backend](platform/qnx/platform_qnx.c) implements the [platform contract](core/platform.h). See `plat_periodic_timer_*` for pulse timers, `plat_set_rt_priority` for FIFO scheduling and `plat_mutex_init` for priority inheritance. The [IPC measurement](core/test_ipc.c) times request and reply through `plat_ipc_*`, which uses `MsgSend`, `MsgReceive` and `MsgReply` on QNX. The [image snippet](build/qnx/qnx.build) packages the cross-built executable.

## License

Apache-2.0. See [LICENSE](LICENSE).
