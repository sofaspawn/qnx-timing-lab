# QNX Timing Lab submission draft

**Proposed category** — Developer Tooling & Host Tools

[Repository](https://github.com/sofaspawn/qnx-timing-lab) · [Build and run](../README.md) · [Codelab](TUTORIAL.md) · [Linux evidence](../evidence/linux/summary.txt)

QNX Timing Lab helps developers investigate late wake-ups, slow IPC and lock contention. A C agent summarizes latency on the target. The Python host saves replayable sessions, compares priority inheritance settings and checks latency budgets in CI. A developer can share an interactive dashboard or a single-run HTML certificate with a reviewer who has no access to the target.

The QNX 8.0 backend includes pulse timers and native message passing. The available recordings cover a Linux KVM guest. QNX cross-compilation, target execution and eligibility remain unconfirmed.

## Demo script for the available Linux replay

| Time | Screen and narration |
|---|---|
| 0:00–0:20 | Open the offline dashboard. “How late did our timer wake up, and would CI catch a regression?” Identify the Linux guest and stress settings. |
| 0:20–1:00 | Select jitter. Trace p99 and maximum through the run. Show the missed expirations and explain why a percentile budget can still pass. |
| 1:00–1:40 | Run `qtl compare evidence/linux/*inversion*.jsonl`. Point to p999 with priority inheritance off and on. Explain that the high-priority thread was waiting for a mutex. |
| 1:40–2:25 | Run `scripts/demo_run.sh`. Show the passing checks, then the deliberate failure using a stricter temporary reference. |
| 2:25–2:50 | Open `out/demo/certificate.html`. Show the build revision, repository, Apache-2.0 license and codelab. |

Before submitting, verify eligibility, validate the [QNX build and guest](QNX_NOTES.md), link real QNX logs and update the video to show the tool running on QNX. Add the public video URL once recorded.
