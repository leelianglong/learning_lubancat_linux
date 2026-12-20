// SPDX-License-Identifier: GPL-2.0
/*
 * watchdog_lab - controlled Linux watchdog ABI experiment.
 *
 * Opens one watchdog, feeds it through WDIOC_KEEPALIVE for a configured
 * interval, then stops feeding while deliberately keeping the fd open.
 * It never exits normally while the countdown is in progress; therefore
 * the expected reset is a hardware watchdog timeout, not a magic-close or
 * process-exit effect.  If the timeout does not happen, it disarms through
 * the magic-close path and exits so a failed trial does not leave the board
 * in a reset loop.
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

static FILE *out;
static int kmsg_fd = -1;

/* Also emit a few milestones into the kernel log for console/pstore correlation. */
static void kmsg_event(const char *fmt, ...)
{
	char msg[256];
	va_list ap;
	int n;

	if (kmsg_fd < 0)
		return;
	n = snprintf(msg, sizeof(msg), "<6>watchdog_lab: ");
	va_start(ap, fmt);
	vsnprintf(msg + n, sizeof(msg) - n, fmt, ap);
	va_end(ap);
	{
		ssize_t ignored = write(kmsg_fd, msg, strlen(msg));

		(void)ignored; /* kernel log mirroring is best-effort only */
	}
}

static double mono_now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

static void log_msg(const char *fmt, ...)
{
	struct timespec rt;
	struct tm tm;
	char wall[40];
	va_list ap;

	clock_gettime(CLOCK_REALTIME, &rt);
	gmtime_r(&rt.tv_sec, &tm);
	strftime(wall, sizeof(wall), "%Y-%m-%dT%H:%M:%SZ", &tm);
	fprintf(out, "%s mono=%.3f ", wall, mono_now());
	va_start(ap, fmt);
	vfprintf(out, fmt, ap);
	va_end(ap);
	fputc('\n', out);
	fflush(out);
	if (out != stdout && out != stderr)
		fsync(fileno(out));
	else
		fsync(STDOUT_FILENO);
}

static void sleep_ms(long ms)
{
	struct timespec req = {
		.tv_sec = ms / 1000,
		.tv_nsec = (ms % 1000) * 1000000L,
	};
	struct timespec left;

	while (nanosleep(&req, &left) < 0 && errno == EINTR)
		req = left;
}

static void print_boot_id(void)
{
	char buf[64];
	FILE *f = fopen("/proc/sys/kernel/random/boot_id", "r");

	if (!f) {
		log_msg("BOOT_ID unavailable errno=%d (%s)", errno, strerror(errno));
		return;
	}
	if (fgets(buf, sizeof(buf), f)) {
		buf[strcspn(buf, "\r\n")] = 0;
		log_msg("BOOT_ID %s", buf);
	}
	fclose(f);
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s [--device PATH] [--feed-sec N] [--interval-ms N] [--log PATH]\n",
		prog);
}

int main(int argc, char **argv)
{
	const char *device = "/dev/watchdog0";
	const char *log_path = NULL;
	long feed_sec = 60;
	long interval_ms = 1000;
	struct watchdog_info info;
	int fd, timeout = 0, timeleft = 0, status = 0, bootstatus = 0;
	long i, feed_count;
	double opened_at;
	int ret;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--device") && i + 1 < argc)
			device = argv[++i];
		else if (!strcmp(argv[i], "--feed-sec") && i + 1 < argc)
			feed_sec = strtol(argv[++i], NULL, 10);
		else if (!strcmp(argv[i], "--interval-ms") && i + 1 < argc)
			interval_ms = strtol(argv[++i], NULL, 10);
		else if (!strcmp(argv[i], "--log") && i + 1 < argc)
			log_path = argv[++i];
		else {
			usage(argv[0]);
			return 2;
		}
	}
	if (feed_sec <= 0 || interval_ms <= 0 || interval_ms > 5000) {
		fprintf(stderr, "feed-sec must be > 0; interval-ms must be 1..5000\n");
		return 2;
	}

	if (log_path) {
		int lf = open(log_path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);

		if (lf < 0) {
			perror("open log");
			return 1;
		}
		out = fdopen(lf, "a");
		if (!out) {
			perror("fdopen log");
			return 1;
		}
	} else {
		out = stdout;
	}
	setvbuf(out, NULL, _IONBF, 0);
	signal(SIGHUP, SIG_IGN);
	kmsg_fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);

	print_boot_id();
	log_msg("START device=%s feed_sec=%ld interval_ms=%ld",
		device, feed_sec, interval_ms);

	fd = open(device, O_WRONLY | O_CLOEXEC);
	if (fd < 0) {
		log_msg("OPEN_FAILED errno=%d (%s)", errno, strerror(errno));
		return 1;
	}
	opened_at = mono_now();
	log_msg("OPEN_OK fd_open_active=1 (opening starts or takes over the watchdog)");

	memset(&info, 0, sizeof(info));
	ret = ioctl(fd, WDIOC_GETSUPPORT, &info);
	if (ret == 0)
		log_msg("SUPPORT options=0x%08x identity=\"%s\"",
			info.options, info.identity);
	else
		log_msg("GETSUPPORT_FAILED errno=%d (%s)", errno, strerror(errno));

	if (ioctl(fd, WDIOC_GETTIMEOUT, &timeout) == 0)
		log_msg("TIMEOUT seconds=%d", timeout);
	else
		log_msg("GETTIMEOUT_FAILED errno=%d (%s)", errno, strerror(errno));
	if (ioctl(fd, WDIOC_GETTIMELEFT, &timeleft) == 0)
		log_msg("TIMELEFT seconds=%d", timeleft);
	if (ioctl(fd, WDIOC_GETSTATUS, &status) == 0)
		log_msg("STATUS bits=0x%08x", status);
	if (ioctl(fd, WDIOC_GETBOOTSTATUS, &bootstatus) == 0)
		log_msg("BOOTSTATUS bits=0x%08x", bootstatus);
	kmsg_event("OPEN_OK timeout=%d options=0x%08x", timeout, info.options);

	feed_count = feed_sec * 1000 / interval_ms + 1;
	for (i = 0; i < feed_count; i++) {
		if (i && interval_ms)
			sleep_ms(interval_ms);
		ret = ioctl(fd, WDIOC_KEEPALIVE, 0);
		if (ret < 0) {
			log_msg("FEED_FAILED index=%ld errno=%d (%s)",
				i, errno, strerror(errno));
			return 1;
		}
		if (i == 0 || i == feed_count - 1 || (i % 5) == 0) {
			timeleft = -1;
			ioctl(fd, WDIOC_GETTIMELEFT, &timeleft);
			log_msg("FEED_OK index=%ld elapsed_sec=%.3f timeleft_after=%d",
				i, mono_now() - opened_at, timeleft);
		}
	}
	log_msg("STOP_FEEDING elapsed_sec=%.3f fd_kept_open=1; no more KEEPALIVE ioctls",
		mono_now() - opened_at);
	kmsg_event("STOP_FEEDING elapsed_sec=%.3f fd_kept_open=1", mono_now() - opened_at);

	/*
	 * Keep the same open fd and only read timeleft.  No write or KEEPALIVE
	 * ioctl happens here.  A watchdog timeout resets the SoC; the lines
	 * immediately before reset remain in the fsynced log.
	 */
	{
		long waited_ms = 0;
		long cap_ms = (long)(timeout > 0 ? timeout + 20 : 90) * 1000;

		while (waited_ms <= cap_ms) {
			sleep_ms(1000);
			waited_ms += 1000;
			timeleft = -1;
			ret = ioctl(fd, WDIOC_GETTIMELEFT, &timeleft);
			if (waited_ms == 1000 || waited_ms % 5000 == 0 || timeleft <= 3 || ret < 0) {
				log_msg("COUNTDOWN elapsed_sec=%.3f timeleft=%d ioctl_ret=%d",
					mono_now() - opened_at, timeleft, ret);
				kmsg_event("COUNTDOWN elapsed_sec=%.3f timeleft=%d",
					   mono_now() - opened_at, timeleft);
			}
		}
		log_msg("NO_RESET_OBSERVED waited_sec=%ld; disarming with magic close",
			waited_ms / 1000);
		kmsg_event("NO_RESET_OBSERVED waited_sec=%ld", waited_ms / 1000);
		if (write(fd, "V", 1) != 1)
			log_msg("MAGIC_CLOSE_WRITE_FAILED errno=%d (%s)", errno, strerror(errno));
		close(fd);
		log_msg("END_DISARMED");
		return 3;
	}
}