# Userspace experiment: build for the board's ARM64 Linux. This is NOT a kernel module.
CROSS_COMPILE ?= aarch64-linux-gnu-
CC := $(CROSS_COMPILE)gcc
CFLAGS ?= -O2 -g -Wall -Wextra
LDFLAGS ?=

all: watchdog_wait

watchdog_wait: watchdog_wait.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

clean:
	rm -f watchdog_wait

.PHONY: all clean