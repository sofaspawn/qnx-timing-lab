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
