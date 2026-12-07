# Linux target configuration

The release validation ran all four sessions consecutively in a local x86-64 Linux guest. The host and guest shared an Intel Core i5-1340P. QEMU 11.1.4 used KVM acceleration, two virtual CPUs, 384 MiB of guest RAM and user-mode networking with TCP port forwarding. The host ran Linux 6.18.65-1-lts. Host load was uncontrolled.

The guest booted the Arch Linux 6.18.65-1-lts kernel in a minimal initramfs. The matching kernel configuration selected `CONFIG_PREEMPT_VOLUNTARY=y`, `CONFIG_PREEMPT_DYNAMIC=y` and `CONFIG_HZ=300`. This was a stock kernel without PREEMPT_RT. The guest lacked the realtime sysfs flag, so the agent correctly recorded its runtime probe as `unknown`.

The guest agent used commit `675d9088526ec4c5d1a94f93b8bfb01427d3ce56`, GCC 16.2.1, optimization level `-O2` and static linking. Its SHA-256 was `46dfe30dccda83bb67231203a73b697abcdeb358f3110fbe05cf30ba4be873ba`. The agent ran as root inside the guest. Each session requested FIFO priority 50, a 1000 µs period, stress level 1 and a 30 s duration. The inversion tests pinned the three participants to one guest CPU.

The host invoked `python scripts/validate_target.py linux 127.0.0.1:17878`. The summary and NDJSON files contain all four results. These measurements describe this guest and host together.
