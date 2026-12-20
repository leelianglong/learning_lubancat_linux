CC = aarch64-linux-gnu-gcc
CFLAGS ?= -O2 -Wall

all: spi_loop

spi_loop: spi_loop.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f spi_loop
