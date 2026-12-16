// SPDX-License-Identifier: GPL-2.0
// SPI 回环自测：短接 40pin 19(MOSI) 与 21(MISO)，写什么就该读回什么
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>

static int pass_cnt, fail_cnt;

static void fill_pattern(uint8_t *tx, size_t len, int kind)
{
	uint32_t s = 0x12345678;
	size_t i;

	for (i = 0; i < len; i++) {
		switch (kind) {
		case 0: tx[i] = 0x00; break;            /* 全 0 */
		case 1: tx[i] = 0xFF; break;            /* 全 1 */
		case 2: tx[i] = 0x55; break;            /* 0101 */
		case 3: tx[i] = 0xAA; break;            /* 1010 */
		case 4: tx[i] = (uint8_t)i; break;      /* 递增 */
		default:                                /* 伪随机 */
			s ^= s << 13; s ^= s >> 17; s ^= s << 5;
			tx[i] = (uint8_t)s;
		}
	}
}

static const char *kind_name(int k)
{
	static const char *n[] = { "0x00", "0xFF", "0x55", "0xAA", "inc", "rand" };
	return k < 6 ? n[k] : "?";
}

static void hexdump(const char *tag, const uint8_t *p, size_t n)
{
	size_t i;
	printf("    %-3s:", tag);
	for (i = 0; i < n && i < 16; i++)
		printf(" %02x", p[i]);
	printf("\n");
}

static int spi_setup(int fd, uint32_t mode, uint8_t bits, uint32_t speed)
{
	if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) < 0) { perror("W_MODE32"); return -1; }
	if (ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0) { perror("W_BITS"); return -1; }
	if (ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0) { perror("W_SPEED"); return -1; }
	return 0;
}

static int spi_xfer(int fd, const uint8_t *tx, uint8_t *rx, size_t len, uint32_t speed)
{
	struct spi_ioc_transfer tr;

	memset(&tr, 0, sizeof(tr));
	tr.tx_buf        = (unsigned long)tx;
	tr.rx_buf        = (unsigned long)rx;
	tr.len           = (uint32_t)len;
	tr.speed_hz      = speed;
	tr.bits_per_word = 8;
	tr.cs_change     = 0;
	return ioctl(fd, SPI_IOC_MESSAGE(1), &tr);
}

static int one_case(int fd, size_t len, int kind, uint32_t speed)
{
	static uint8_t tx[8192], rx[8192];
	size_t i;
	int ret;

	memset(tx, 0, sizeof(tx));
	memset(rx, 0, sizeof(rx));
	fill_pattern(tx, len, kind);

	ret = spi_xfer(fd, tx, rx, len, speed);
	if (ret < 0) {
		printf("FAIL len=%-4zu pat=%-4s transfer error ret=%d\n",
		       len, kind_name(kind), ret);
		fail_cnt++;
		return -1;
	}

	for (i = 0; i < len; i++) {
		if (tx[i] != rx[i]) {
			printf("FAIL len=%-4zu pat=%-4s speed=%-9u first mismatch @%zu: tx=%02x rx=%02x\n",
			       len, kind_name(kind), speed, i, tx[i], rx[i]);
			hexdump("tx", tx, len);
			hexdump("rx", rx, len);
			fail_cnt++;
			return -1;
		}
	}

	pass_cnt++;
	return 0;
}

int main(int argc, char **argv)
{
	const char *dev;
	uint32_t mode = 0, speed = 1000000;
	uint8_t bits = 8;
	static const size_t lens[] = { 1, 2, 3, 7, 8, 16, 31, 64, 100, 256, 512, 1024, 4096 };
	static const uint32_t speeds[] = { 500000, 1000000, 5000000, 10000000, 20000000, 24000000 };
	int fd, k;
	size_t li;
	int m;

	if (argc < 2) {
		fprintf(stderr, "usage: %s <spi-dev> [mode] [speed_hz]\n", argv[0]);
		return 1;
	}
	dev = argv[1];
	if (argc >= 3)
		mode = (uint32_t)strtoul(argv[2], NULL, 0);
	if (argc >= 4)
		speed = (uint32_t)strtoul(argv[3], NULL, 0);

	fd = open(dev, O_RDWR);
	if (fd < 0) {
		perror("open");
		return 1;
	}

	if (spi_setup(fd, mode, bits, speed) < 0) {
		close(fd);
		return 1;
	}

	printf("device : %s\n", dev);
	printf("mode   : 0x%x\n", mode);
	printf("bits   : %u\n", bits);
	printf("speed  : %u Hz\n", speed);
	printf("---------------- pin19(MOSI) <-> pin21(MISO) ----------------\n");

	/* 1) 各种长度 × 各种图案 */
	for (li = 0; li < sizeof(lens) / sizeof(lens[0]); li++)
		for (k = 0; k < 6; k++)
			one_case(fd, lens[li], k, speed);

	printf("---- patterns: %d pass, %d fail ----\n", pass_cnt, fail_cnt);

	/* 2) 速度扫描（长度 64，0x55 图案） */
	{
		int p0 = pass_cnt, f0 = fail_cnt;
		for (li = 0; li < sizeof(speeds) / sizeof(speeds[0]); li++) {
			int r = one_case(fd, 64, 2, speeds[li]);
			printf("speed %-9u Hz : %s\n", speeds[li], r == 0 ? "OK" : "FAIL");
		}
		printf("---- speed sweep: %d pass, %d fail ----\n",
		       pass_cnt - p0, fail_cnt - f0);
	}

	/* 3) 模式扫描（0..3，1MHz） */
	{
		int p0 = pass_cnt, f0 = fail_cnt;
		for (m = 0; m < 4; m++) {
			if (spi_setup(fd, (uint32_t)m, 8, speed) < 0) {
				printf("mode %d : setup failed\n", m);
				fail_cnt++;
				continue;
			}
			int r = one_case(fd, 64, 2, speed);
			printf("mode %d : %s\n", m, r == 0 ? "OK" : "FAIL");
		}
		spi_setup(fd, mode, bits, speed);	/* 恢复 */
		printf("---- mode sweep: %d pass, %d fail ----\n",
		       pass_cnt - p0, fail_cnt - f0);
	}

	close(fd);

	printf("================ %s (pass=%d fail=%d) ================\n",
	       fail_cnt ? "FAILED" : "ALL PASS", pass_cnt, fail_cnt);
	return fail_cnt ? 1 : 0;
}