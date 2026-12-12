# QNX Timing Lab submission draft

**Proposed category** — Developer Tooling & Host Tools

[Repository](https://github.com/sofaspawn/qnx-timing-lab) · [Build and run](../README.md) · [Codelab](TUTORIAL.md) · [Linux evidence](../evidence/linux/summary.txt)

QNX Timing Lab helps developers investigate late wake-ups, slow IPC and lock contention. A C agent summarizes latency on the target. The Python host saves replayable sessions, compares priority inheritance settings and checks latency budgets in CI. A developer can share an interactive dashboard or a single-run HTML certificate with a reviewer who has no access to the target.

The host command `qtl qnx-kit` packages the native agent, architecture-specific build plan, image include and validation tools for QNX 8.0. The QNX 8.0 backend includes pulse timers and native message passing. The available recordings cover a Linux KVM guest. QNX cross-compilation and target execution remain unverified. GitHub records the public repository creation date as 6 December 2026, within the [official submission period](https://qnx.devpost.com/rules). The rules allow tools running on a host that support QNX 8.0 software.

## [Recorded host walkthrough](../evidence/linux/walkthrough.mp4)

| Time | Screen and narration |
|---|---|
| 0:00–0:08 | Prepare a QNX 8.0 x86-64 agent kit on the host. Show the build target and IFS path. |
| 0:08–0:14 | Introduce lock contention and the recorded Linux guest. |
| 0:14–0:37 | Replay both priority inheritance settings together. Compare the high-priority thread’s wait at p99.9 and the distribution. |
| 0:37–0:45 | Check jitter against its baseline. Halve a temporary reference and show the expected failure. |
| 0:45–0:56 | Show the timing certificate, demo command, repository, license and codelab. |

The recording uses real Linux traces and host output. A public YouTube link and final Devpost submission are outstanding. No QNX guest results are claimed.
