CC = aarch64-linux-gnu-gcc
CFLAGS ?= -O2 -Wall -Wextra

envmon: envmon.c font8x16.h
	$(CC) $(CFLAGS) -o $@ envmon.c

clean:
	rm -f envmon