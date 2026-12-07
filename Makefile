CC ?= cc
CPPFLAGS += -Icore -D_POSIX_C_SOURCE=200809L
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
CORE_SRC := core/runner.c core/hist.c core/proto.c core/stress.c core/test_jitter.c core/test_ipc.c core/test_inversion.c
LINUX_SRC := platform/linux/platform_linux.c
HEADERS := $(wildcard core/*.h)
.PHONY: linux test clean
linux: build/linux/qtl-agent

build/linux/qtl-agent: agent/main.c $(CORE_SRC) $(LINUX_SRC) $(HEADERS)
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) $(LDFLAGS) -pthread -o $@

build/linux/test-core: tests/c/test_core.c $(CORE_SRC) $(LINUX_SRC) $(HEADERS)
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) $(LDFLAGS) -pthread -o $@

test: build/linux/test-core
	./build/linux/test-core

clean:
	$(RM) -r build/linux out/qnx-x86_64 out/qnx-aarch64

include build/qnx/targets.mk
