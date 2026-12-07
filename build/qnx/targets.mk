QCC ?= qcc
QNX_CFLAGS ?= -O2 -Wall -Wextra
QNX_AGENT_SOURCES := agent/main.c $(wildcard core/*.c) platform/qnx/platform_qnx.c
QNX_AGENT_HEADERS := $(wildcard core/*.h agent/*.h)

.PHONY: qnx-x86_64 qnx-aarch64
qnx-x86_64: out/qnx-x86_64/qtl-agent
qnx-aarch64: out/qnx-aarch64/qtl-agent

out/qnx-x86_64/qtl-agent: QNX_VARIANT := gcc_ntox86_64
out/qnx-aarch64/qtl-agent: QNX_VARIANT := gcc_ntoaarch64le
out/qnx-x86_64/qtl-agent out/qnx-aarch64/qtl-agent: $(QNX_AGENT_SOURCES) $(QNX_AGENT_HEADERS) build/qnx/targets.mk
	mkdir -p $(@D)
	$(QCC) -V$(QNX_VARIANT) -std=c11 -D_QNX_SOURCE -Icore $(QNX_CFLAGS) $(QNX_AGENT_SOURCES) -lsocket -o $@
