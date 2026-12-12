# Project state

- Phase 1 contracts drafted for human review. Wire version 1, platform interface and example SLO are ready.
- Review the histogram convention, strict FIFO requirement, inversion pairing and inclusive SLO limits before freezing. Record later contract changes here.
- Phase 2 starts after review. L0, QNX cross-build and target measurements are pending.
- Phase 0 public repository, submission dates and QNX hello-world confirmation are outstanding. Neither qcc nor QEMU x86_64 was on the workspace PATH.

## Contract freeze
- The maintainer approved implementation. The Phase 1 platform and v1 wire contracts are frozen.
- The public main branch starts from the contract commit. The local execution guide is excluded from its history.
- The host, C measurements and platform backends use the same nanosecond summaries and explicit scheduling errors.
- Extended the frozen platform interface with explicit background-thread scheduling. QNX default thread priorities can exceed a requested FIFO measurement priority. Each backend must create load workers below the lowest test participant or report a platform error. Wire v1 is unchanged.

## Linux verification and QNX handoff
- L0 passed. C tests, 15 Python tests, packaged dashboard assets, a live WebSocket feed from the Linux guest, and the hosted Linux FIFO smoke job were verified.
- Four full release traces, kernel configuration, build identity and an offline jitter certificate are in evidence/linux/. Replay passed the recorded baseline and rejected a deliberately lowered baseline.
- The QNX 8.0 backend, x86-64/AArch64 build targets, image snippet and validation script are ready for the licensed SDP. Only the make recipes were dry-run. L1 and L2 are pending.
- After L1, boot the configured QNX guest, run the validation script, and review evidence/qnx/summary.txt. QNX comparisons, submission assets and QNX baseline CI await real target evidence.

## Host-only delivery
- The hands-off requirement replaces the manual QNX gate for host development. No SDP or target was found. L1 and L2 remain unverified.
- Wire v1 and platform contracts remain frozen. Use recorded Linux sessions for offline replay and keep QNX claims separate.
- Public repository creation timestamp from GitHub is 2026-12-06T18:02:00Z. Eligibility dates are unconfirmed.
