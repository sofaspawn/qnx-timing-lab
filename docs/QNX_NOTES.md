# QNX 8.0 backend

The backend targets QNX OS 8.0 on QEMU x86_64 and AArch64. The API choices below follow the public SDP 8.0 references. **TODO(verify-on-qnx)** Cross-compile with installed SDP headers and run on the target. Neither a QNX cross-build nor target measurements have been verified here.

## Build and deploy

In a shell with the licensed SDP 8.0 environment sourced, run the following from the repository root for QEMU x86_64.

```sh
qcc -V
make qnx-x86_64
export QTL_AGENT_DIR="$PWD/out/qnx-x86_64"
```

For a Pi 5 image, use `make qnx-aarch64` and export `QTL_AGENT_DIR="$PWD/out/qnx-aarch64"`. The targets select `gcc_ntox86_64` and `gcc_ntoaarch64le` respectively. They compile with `_QNX_SOURCE` to expose QNX extensions in C11 mode and link the TCP agent with libsocket. [qcc reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/q/qcc.html)

Add `[+include] /absolute/path/to/build/qnx/qnx.build` to the file list of your existing working BSP/Quick Start IFS buildfile. Replace the example path with the actual path. Rebuild and boot that image with the same board or QEMU configuration. The snippet locates the agent through `QTL_AGENT_DIR` and installs it as `/proc/boot/qtl-agent`. It requires the image's networking stack, shared socket library and runtime loader. Configure the guest startup sequence to launch `/proc/boot/qtl-agent` after networking is ready. Forward guest TCP 7878 to host loopback in the QEMU configuration. [mkifs buildfile syntax](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/m/mkifs.html)

## Unattended QEMU validation

The optional job uses an isolated Linux x86-64 runner with the labels `self-hosted`, `linux`, `x64`, `qnx-8`. Restrict runner access to the reviewed workflow on protected `main` through runner group controls. Keep the runner disabled if untrusted workflows could use it. Provision Python 3.10+ with venv and pip, make, a licensed SDP environment and a working x86-64 QEMU image configuration outside the checkout. Keep SDK files, license material and images on the runner.

Set these environment variables on the runner. The hooks are absolute executable paths provided by the runner administrator. Both run from the repository root, without arguments.

* `QTL_QNX_START` rebuilds the configured image with `build/qnx/qnx.build` and the freshly exported `QTL_AGENT_DIR`, boots a new guest with agent autostart and returns after launching it in the background. Fail if the forwarded port is already occupied.
* `QTL_QNX_STOP` stops only that guest and cleans up even after partial startup. Make it safe to invoke when no guest was created. Use an ephemeral runner or an external cleanup mechanism for abrupt runner loss.
* `QTL_QNX_TARGET` optionally overrides `127.0.0.1:7878`.

With the SDP and installed host CLI active, `scripts/qnx_ci.sh` builds the x86-64 agent, invokes the hooks around validation, and writes to `evidence/qnx/` or its first argument. Validation retries connection failures for 90 seconds while waiting for a QNX 8 hello. It records jitter, IPC and both PI modes for 30 seconds each at stress level 1. No console input is needed.

Set repository variable `QTL_QNX_CI=true` after provisioning. Pushes to main and manual runs on main then upload the four validated traces and summary as a workflow artifact. Pull requests run only the hosted Linux job. The job never promotes measurements automatically. After review, commit real logs under `evidence/qnx/` and matching `baselines/qnx-*.json` files using the `source`, `start` and measured `p999` format in `baselines/linux-stock.json`. Hosted CI replays each against the packaged SLO and baseline even without a licensed runner.

## Measurement details

* `plat_now_ns` reads `clock_gettime_mon_ns()`, the same clock used by absolute timer deadlines. `plat_cycles` reads `ClockCycles()` and the handshake reports its hardware frequency from `SYSPAGE_ENTRY(qtime)->cycles_per_sec`. Startup reads the system tick with `ClockPeriod(CLOCK_MONOTONIC, NULL, &tick, 0)` and logs it to stderr. Capture that line alongside the target's boot configuration for comparisons. [Monotonic time](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/clock_gettime_ns.html) · [Cycle counter](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/clockcycles.html) · [Tick period](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/clockperiod.html)
* Jitter creates a `CLOCK_MONOTONIC` timer with `SIGEV_PULSE_INIT` and waits in `MsgReceivePulse` on a private channel. Each wait arms one absolute deadline on the original periodic schedule. At wakeup it counts all periods due since the oldest deadline. QNX queues timer pulses individually, so one-shot arming avoids replaying a backlog as fresh observations after a stall. Each QNX sample includes the cost of this delivery path, and sub-tick requests can accumulate misses at the timer's configured resolution. [Pulse timer example](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/timer_create.html) · [Pulse queuing and overrun semantics](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/timer_getoverrun.html)
* IPC uses a private intra-process `ChannelCreate`, a side-channel `ConnectAttach`, and a four-byte token passed through `MsgSend`, `MsgReceive` and `MsgReply`. The server keeps QNX 8's `rcvid_t` until reply. Shutdown destroys the channel to wake blocked participants and detaches the invalidated connection after they finish. [Channels](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channelcreate.html) · [Receive IDs](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgreceive.html) · [Channel teardown](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channeldestroy.html)
* Measurement threads set and read back their FIFO priority. Stress threads start with explicit `SCHED_RR` at the lowest RR priority, below their measurement workload. Deployments can restrict priorities with `PROCMGR_AID_PRIORITY`. Inversion threads query and set their own 64-bit CPU runmasks using `ThreadCtl`. The selected single CPU must be a valid target cluster. The test requests `PTHREAD_PRIO_INHERIT` or `PTHREAD_PRIO_NONE` explicitly for the contended mutex. [Scheduling attributes](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.getting_started/topic/s1_procs_Thread_attributes_scheduling.html) · [Priority range](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/overview_Priority_range.html) · [Runmasks](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/threadctl.html) · [Mutex protocols](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/pthread_mutexattr_setprotocol.html)

**TODO(verify-on-qnx)** Check the installed SDP variant, IFS dependencies, accepted priorities and single-CPU clusters. Exercise jitter with a delayed reader and interrupt an active IPC run. Preserve actual target output for the QNX evidence gate.
