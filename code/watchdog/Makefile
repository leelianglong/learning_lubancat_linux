CROSS_COMPILE ?= aarch64-linux-gnu-
CC := $(CROSS_COMPILE)gcc
CFLAGS ?= -O2 -g -Wall -Wextra
LDFLAGS ?=

all: watchdog_lab

watchdog_lab: watchdog_lab.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

clean:
	rm -f watchdog_lab

.PHONY: all clean