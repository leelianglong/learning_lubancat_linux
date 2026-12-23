// SPDX-License-Identifier: GPL-2.0
/*
 * watchdog_wait - a small guided watchdog experiment.
 *
 * While the stop file does not exist, feed the watchdog once per second.
 * When the stop file appears, stop feeding but keep the same fd open and
 * only observe WDIOC_GETTIMELEFT.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/watchdog.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static FILE *log_file;

static double mono_now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

static void log_msg(const char *fmt, ...)
{
	char body[512], line[640];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(body, sizeof(body), fmt, ap);
	va_end(ap);
	snprintf(line, sizeof(line), "mono=%.3f %s\n", mono_now(), body);

	if (log_file) {
		fputs(line, log_file);
		fflush(log_file);
		fsync(fileno(log_file));
	}
	fputs(line, stdout);
	fflush(stdout);
}

static void sleep_one_second(void)
{
	struct timespec req = { .tv_sec = 1, .tv_nsec = 0 }, left;

	while (nanosleep(&req, &left) < 0 && errno == EINTR)
		req = left;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s [--device PATH] [--stop PATH] [--log PATH]\n"
		"  --device default: /dev/watchdog0\n"
		"  --stop   default: /home/cat/lab/watchdog-learn/stop\n"
		"  --log    optional persistent copy; terminal output is always shown\n",
		prog);
}

int main(int argc, char **argv)
{
	const char *device = "/dev/watchdog0"; //这个是watchdog的设备名称。
	const char *stop_path = "/home/cat/lab/watchdog-learn/stop";
	const char *log_path = NULL;
	struct watchdog_info info;
	int fd, timeout = 0, timeleft, status = 0, ret, tick = 0;
	long waited = 0, limit;
	double started;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--device") && i + 1 < argc)
			device = argv[++i];
		else if (!strcmp(argv[i], "--stop") && i + 1 < argc)
			stop_path = argv[++i];
		else if (!strcmp(argv[i], "--log") && i + 1 < argc)
			log_path = argv[++i];
		else {
			usage(argv[0]);
			return 2;
		}
	}

	signal(SIGHUP, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);
	setvbuf(stdout, NULL, _IONBF, 0);

	/* Never open if a stale control file would stop feeding immediately. */
	if (access(stop_path, F_OK) == 0) {
		fprintf(stderr, "REFUSING: stop file already exists: %s\n", stop_path);
		return 2;
	}

	if (log_path) {
		log_file = fopen(log_path, "w");
		if (!log_file) {
			fprintf(stderr, "cannot open log %s: %s\n", log_path, strerror(errno));
			return 1;
		}
		setvbuf(log_file, NULL, _IONBF, 0);
	}

	log_msg("START device=%s stop_file=%s", device, stop_path);
	log_msg("WAITING_FOR_STOP_FILE: feeding once per second until the file exists");

	fd = open(device, O_WRONLY | O_CLOEXEC);
	if (fd < 0) {
		log_msg("OPEN_FAILED errno=%d (%s)", errno, strerror(errno));
		return 1;
	}
	started = mono_now();
	log_msg("OPEN_OK: watchdog is now active and owned by this process");

	memset(&info, 0, sizeof(info));
	ret = ioctl(fd, WDIOC_GETSUPPORT, &info);
	if (ret == 0)
		log_msg("SUPPORT options=0x%08x identity=\"%s\"", info.options, info.identity);
	else
		log_msg("GETSUPPORT_FAILED errno=%d (%s)", errno, strerror(errno));

	if (ioctl(fd, WDIOC_GETTIMEOUT, &timeout) == 0)
		log_msg("TIMEOUT seconds=%d", timeout);
	else
		log_msg("GETTIMEOUT_FAILED errno=%d (%s)", errno, strerror(errno));

	if (ioctl(fd, WDIOC_GETSTATUS, &status) == 0)
		log_msg("STATUS bits=0x%08x", status);

	/* The ONLY feeding site.  The stop-file check happens before each ping. */
	while (access(stop_path, F_OK) != 0) {
		ret = ioctl(fd, WDIOC_KEEPALIVE, 0);
		if (ret < 0) {
			log_msg("FEED_FAILED tick=%d errno=%d (%s)", tick, errno, strerror(errno));
			close(fd);
			return 1;
		}
		if (tick < 5 || tick % 5 == 0) {
			timeleft = -1;
			ioctl(fd, WDIOC_GETTIMELEFT, &timeleft);
			log_msg("FEED tick=%d elapsed_sec=%.3f timeleft_after=%d",
				tick, mono_now() - started, timeleft);
		}
		tick++;
		sleep_one_second();
	}

	timeleft = -1;
	ioctl(fd, WDIOC_GETTIMELEFT, &timeleft);
	log_msg("STOP_FEEDING elapsed_sec=%.3f timeleft=%d fd_kept_open=1",
		mono_now() - started, timeleft);
	log_msg("NOW_ONLY_READING_TIMELEFT; no KEEPALIVE ioctl below");

	/* No feeding here.  Keep exactly the same fd open until reset. */
	limit = (timeout > 0 ? timeout : 44) + 20;
	for (;;) {
		sleep_one_second();
		waited++;
		timeleft = -1;
		ret = ioctl(fd, WDIOC_GETTIMELEFT, &timeleft);
		log_msg("COUNTDOWN since_stop_sec=%ld elapsed_sec=%.3f timeleft=%d ret=%d",
			waited, mono_now() - started, timeleft, ret);
		if (waited >= limit) {
			log_msg("NO_RESET_OBSERVED after %ld seconds; writing V and closing", waited);
			if (write(fd, "V", 1) != 1)
				log_msg("MAGIC_CLOSE_WRITE_FAILED errno=%d (%s)", errno, strerror(errno));
			close(fd);
			return 3;
		}
	}
}