// SPDX-License-Identifier: GPL-2.0
/*
 * envmon - LubanCat-2N WiFi environment monitor (stage 5)
 *
 * DHT11 (IIO) -> SSD1306 (/dev/labssd) -> ESP-01S (/dev/labesp, serdev) -> PC:8080
 *
 * 用法: envmon [--host 192.168.1.10] [--port 8080] [--interval 5] [--once] [--verbose]
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <time.h>
#include <poll.h>
#include <stdint.h>

#include "font8x16.h"

#define OLED_DEV	"/dev/labssd"
#define ESP_DEV		"/dev/labesp"
#define DHT_NAME	"lab-dht11"
#define OLED_W		128
#define OLED_H		64
#define OLED_FB_SIZE	(OLED_W * OLED_H / 8)

static int g_verbose;

/* ---------------- sysfs 小工具 ---------------- */

static int read_text(const char *path, char *buf, size_t bufsz)
{
	FILE *f = fopen(path, "r");
	size_t n;

	if (!f)
		return -1;
	if (!fgets(buf, bufsz, f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	n = strlen(buf);
	while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
		buf[--n] = '\0';
	return 0;
}

static int read_long_file(const char *path, long *out)
{
	char buf[64], *end;
	long v;

	if (read_text(path, buf, sizeof(buf)) < 0)
		return -1;
	errno = 0;
	v = strtol(buf, &end, 10);
	if (end == buf || errno)
		return -1;
	*out = v;
	return 0;
}

/* 在 /sys/bus/iio/devices 里按 name 找，别写死 iio:device1 */
static int find_dht(char *dir, size_t dirsz)
{
	DIR *d = opendir("/sys/bus/iio/devices");
	struct dirent *de;

	if (!d)
		return -1;
	while ((de = readdir(d))) {
		char path[PATH_MAX], name[64];

		if (strncmp(de->d_name, "iio:device", 10) != 0)
			continue;
		snprintf(path, sizeof(path), "/sys/bus/iio/devices/%s/name",
			 de->d_name);
		if (read_text(path, name, sizeof(name)) == 0 &&
		    strcmp(name, DHT_NAME) == 0) {
			snprintf(dir, dirsz, "/sys/bus/iio/devices/%s",
				 de->d_name);
			closedir(d);
			return 0;
		}
	}
	closedir(d);
	return -1;
}

static int read_dht(const char *dir, long *temp_mc, long *humi_mrh)
{
	char path[PATH_MAX + 64];

	snprintf(path, sizeof(path), "%s/in_temp_input", dir);
	if (read_long_file(path, temp_mc) < 0)
		return -1;
	snprintf(path, sizeof(path), "%s/in_humidityrelative_input", dir);
	if (read_long_file(path, humi_mrh) < 0)
		return -1;
	return 0;
}

/* ---------------- OLED：128x64，8x16 字库，page 布局 ---------------- */

static unsigned char fb[OLED_FB_SIZE];

static void fb_clear(void)
{
	memset(fb, 0, sizeof(fb));
}

static void fb_draw_text(int x0, int y0, const char *s)
{
	for (; *s; s++, x0 += 8) {
		unsigned int c = (unsigned char)*s;
		int r, b;

		if (c < 32 || c > 126)
			c = '?';
		for (r = 0; r < 16; r++) {
			int y = y0 + r;
			unsigned char bits = font8x16[c - 32][r];

			if (y < 0 || y >= OLED_H)
				continue;
			for (b = 0; b < 8; b++) {
				int x = x0 + b;

				if (x < 0 || x >= OLED_W)
					continue;
				if (bits & (0x80 >> b))
					fb[(y / 8) * OLED_W + x] |=
						(unsigned char)(1u << (y % 8));
			}
		}
	}
}

/*
 * labssd 的 fops 是 .llseek = no_llseek，写又使用 *ppos（写完变成 1024）。
 * 所以每一帧都要重新 open→write(1024)→close，不能靠 lseek(fd,0) 复位。
 */
static int fb_flush(void)
{
	int fd;
	ssize_t n;

	fd = open(OLED_DEV, O_WRONLY);
	if (fd < 0) {
		fprintf(stderr, "envmon: open %s: %s\n", OLED_DEV,
			strerror(errno));
		return -1;
	}
	do {
		n = write(fd, fb, sizeof(fb));
	} while (n < 0 && errno == EINTR);
	if (n != (ssize_t)sizeof(fb))
		fprintf(stderr, "envmon: write %s: %s (n=%zd)\n", OLED_DEV,
			n < 0 ? strerror(errno) : "short write", n);
	close(fd);
	return n == (ssize_t)sizeof(fb) ? 0 : -1;
}

static int show_ui(long temp_mc, long humi_mrh, int seq,
		   const char *time_hm, int sent_ok)
{
	char l2[64], l3[64], l4[64];

	snprintf(l2, sizeof(l2), "T:%ld.%ldC H:%ld.%ld%%",
		 temp_mc / 1000, (temp_mc % 1000) / 100,
		 humi_mrh / 1000, (humi_mrh % 1000) / 100);
	snprintf(l3, sizeof(l3), "TIME:%s", time_hm);
	snprintf(l4, sizeof(l4), sent_ok ? "SENT:%d" : "SEND ERR", seq);

	fb_clear();
	fb_draw_text(0, 0, "LABCAT ENVMON");
	fb_draw_text(0, 16, l2);
	fb_draw_text(0, 32, l3);
	fb_draw_text(0, 48, l4);
	return fb_flush();
}

/* ---------------- /dev/labesp 的最小 AT 客户端 ---------------- */

struct atdev {
	int fd;
	unsigned char buf[8192];
	size_t len;
};

static int at_write_all(struct atdev *a, const void *data, size_t n)
{
	const unsigned char *p = data;

	while (n) {
		ssize_t w = write(a->fd, p, n);

		if (w < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (w == 0)
			return -1;
		p += w;
		n -= (size_t)w;
	}
	return 0;
}

static void at_flush(struct atdev *a)
{
	unsigned char tmp[512];

	while (read(a->fd, tmp, sizeof(tmp)) > 0)
		;
	a->len = 0;
	a->buf[0] = 0;
}

/* 读到 ok1/ok2 或 bad1/bad2 出现；0=ok，-1=error/timeout */
static int at_read_until(struct atdev *a, int timeout_ms,
			 const char *ok1, const char *ok2,
			 const char *bad1, const char *bad2)
{
	struct timespec t0;
	long long deadline_ms;
	int first = 1;

	while (1) {
		if (ok1 && memmem(a->buf, a->len, ok1, strlen(ok1)))
			return 0;
		if (ok2 && memmem(a->buf, a->len, ok2, strlen(ok2)))
			return 0;
		if (bad1 && memmem(a->buf, a->len, bad1, strlen(bad1)))
			return -1;
		if (bad2 && memmem(a->buf, a->len, bad2, strlen(bad2)))
			return -1;

		if (first) {
			clock_gettime(CLOCK_MONOTONIC, &t0);
			deadline_ms = (long long)t0.tv_sec * 1000 +
				      t0.tv_nsec / 1000000 + timeout_ms;
			first = 0;
		}

		{
			struct timespec now;
			struct pollfd pfd;
			long long remain;
			int r;
			ssize_t n;

			clock_gettime(CLOCK_MONOTONIC, &now);
			remain = deadline_ms - ((long long)now.tv_sec * 1000 +
						now.tv_nsec / 1000000);
			if (remain <= 0)
				return -1;

			pfd.fd = a->fd;
			pfd.events = POLLIN;
			pfd.revents = 0;
			r = poll(&pfd, 1, (int)remain);
			if (r < 0) {
				if (errno == EINTR)
					continue;
				return -1;
			}
			if (r == 0)
				return -1;
			if (a->len + 1 >= sizeof(a->buf))
				return -1;
			n = read(a->fd, a->buf + a->len,
				 sizeof(a->buf) - 1 - a->len);
			if (n < 0) {
				if (errno == EINTR || errno == EAGAIN)
					continue;
				return -1;
			}
			if (n == 0)
				continue;
			a->len += (size_t)n;
			a->buf[a->len] = 0;
			if (g_verbose)
				fwrite(a->buf, 1, a->len, stderr);
		}
	}
}

static int at_cmd(struct atdev *a, const char *cmd, int timeout_ms)
{
	at_flush(a);
	if (at_write_all(a, cmd, strlen(cmd)) < 0)
		return -1;
	return at_read_until(a, timeout_ms, "OK", NULL, "ERROR", NULL);
}

static int at_open(struct atdev *a)
{
	a->fd = open(ESP_DEV, O_RDWR | O_NONBLOCK);
	a->len = 0;
	a->buf[0] = 0;
	if (a->fd < 0) {
		fprintf(stderr, "envmon: open %s: %s\n", ESP_DEV,
			strerror(errno));
		return -1;
	}

	at_flush(a);
	at_write_all(a, "AT\r\n", 4);
	if (at_read_until(a, 2000, "OK", NULL, "ERROR", NULL) < 0) {
		fprintf(stderr, "envmon: AT handshake failed\n");
		return -1;
	}
	if (at_cmd(a, "ATE0\r\n", 2000) < 0) {
		fprintf(stderr, "envmon: ATE0 failed\n");
		return -1;
	}
	/* 可能是上次留下的 TCP 连接：没有连接时这条会回 ERROR，忽略 */
	at_cmd(a, "AT+CIPCLOSE\r\n", 1000);
	if (at_cmd(a, "AT+CIPMUX=0\r\n", 2000) < 0) {
		fprintf(stderr, "envmon: AT+CIPMUX=0 failed\n");
		return -1;
	}
	return 0;
}

static int send_report(struct atdev *a, const char *host, int port,
		       const char *payload, int len)
{
	char cmd[160];

	/* 保证从干净的单连接状态开始 */
	at_cmd(a, "AT+CIPCLOSE\r\n", 1000);

	snprintf(cmd, sizeof(cmd), "AT+CIPSTART=\"TCP\",\"%s\",%d\r\n",
		 host, port);
	at_flush(a);
	if (at_write_all(a, cmd, strlen(cmd)) < 0 ||
	    at_read_until(a, 5000, "OK", NULL, "ERROR", NULL) < 0) {
		fprintf(stderr, "envmon: AT+CIPSTART %s:%d failed\n", host, port);
		return -1;
	}

	snprintf(cmd, sizeof(cmd), "AT+CIPSEND=%d\r\n", len);
	at_flush(a);
	if (at_write_all(a, cmd, strlen(cmd)) < 0 ||
	    at_read_until(a, 2000, ">", NULL, "ERROR", NULL) < 0) {
		fprintf(stderr, "envmon: AT+CIPSEND prompt failed\n");
		at_cmd(a, "AT+CIPCLOSE\r\n", 1000);
		return -1;
	}

	if (at_write_all(a, payload, (size_t)len) < 0 ||
	    at_read_until(a, 5000, "SEND OK", NULL, "SEND FAIL",
			  "ERROR") < 0) {
		fprintf(stderr, "envmon: send payload failed\n");
		at_cmd(a, "AT+CIPCLOSE\r\n", 1000);
		return -1;
	}

	at_cmd(a, "AT+CIPCLOSE\r\n", 2000);
	return 0;
}

/* ---------------- main ---------------- */

static void usage(const char *p)
{
	fprintf(stderr,
		"Usage: %s [--host IP] [--port PORT] [--interval SEC] [--once] [--verbose]\n",
		p);
}

int main(int argc, char **argv)
{
	const char *host = "192.168.1.10";
	int port = 8080, interval = 5, once = 0, rc = 0, seq = 0;
	char dhtdir[PATH_MAX];
	struct atdev at;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--host") && i + 1 < argc) {
			host = argv[++i];
		} else if (!strcmp(argv[i], "--port") && i + 1 < argc) {
			port = atoi(argv[++i]);
		} else if (!strcmp(argv[i], "--interval") && i + 1 < argc) {
			interval = atoi(argv[++i]);
		} else if (!strcmp(argv[i], "--once")) {
			once = 1;
		} else if (!strcmp(argv[i], "--verbose")) {
			g_verbose = 1;
		} else if (!strcmp(argv[i], "--help")) {
			usage(argv[0]);
			return 0;
		} else {
			usage(argv[0]);
			return 2;
		}
	}
	if (port < 1 || port > 65535 || interval < 1) {
		usage(argv[0]);
		return 2;
	}

	if (find_dht(dhtdir, sizeof(dhtdir)) < 0) {
		fprintf(stderr, "envmon: no IIO device named %s\n", DHT_NAME);
		return 1;
	}
	if (at_open(&at) < 0)
		return 1;

	for (;;) {
		long temp_mc, humi_mrh;
		char ts[32], hms[16], payload[256];
		struct tm tmv;
		time_t now;
		int len, ok, oled_ok;

		if (read_dht(dhtdir, &temp_mc, &humi_mrh) < 0) {
			fprintf(stderr, "envmon: DHT read failed\n");
			if (once) {
				rc = 1;
				break;
			}
			sleep(interval);
			continue;
		}

		now = time(NULL);
		localtime_r(&now, &tmv);
		strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S", &tmv);
		strftime(hms, sizeof(hms), "%H:%M:%S", &tmv);

		len = snprintf(payload, sizeof(payload),
			       "{\"ts\":\"%s\",\"seq\":%d,\"temp_c\":%ld.%ld,\"humi_pct\":%ld.%ld}\n",
			       ts, seq + 1,
			       temp_mc / 1000, (temp_mc % 1000) / 100,
			       humi_mrh / 1000, (humi_mrh % 1000) / 100);
		if (len <= 0 || len >= (int)sizeof(payload)) {
			fprintf(stderr, "envmon: JSON too long\n");
			rc = 1;
			break;
		}

		ok = send_report(&at, host, port, payload, len) == 0;
		if (ok)
			seq++;

		oled_ok = show_ui(temp_mc, humi_mrh, seq, hms, ok);
		fprintf(stderr,
			"envmon: T=%ld.%ldC H=%ld.%ld%% seq=%d -> %s%s\n",
			temp_mc / 1000, (temp_mc % 1000) / 100,
			humi_mrh / 1000, (humi_mrh % 1000) / 100,
			seq, ok ? "SENT" : "SEND ERR",
			oled_ok ? " (OLED error)" : "");

		if (once) {
			rc = (ok && oled_ok == 0) ? 0 : 1;
			break;
		}
		sleep((unsigned int)interval);
	}

	close(at.fd);
	return rc;
}