/* test_sigio.c — 收到 SIGIO 才去读，验证驱动的 fasync 实现 */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>

static int fd;

static void on_sigio(int sig)
{
	char buf[32];
	int n = read(fd, buf, sizeof(buf) - 1);

	if (n > 0) {
		buf[n] = 0;
		printf("[SIGIO] %s", buf);
		fflush(stdout);
	}
}

int main(void)
{
	fd = open("/dev/labkey", O_RDONLY);
	if (fd < 0) {
		perror("open");
		return 1;
	}

	signal(SIGIO, on_sigio);

	/* ① 指定信号的接收者是自己 */
	if (fcntl(fd, F_SETOWN, getpid()) < 0) {
		perror("F_SETOWN");
		return 1;
	}

	/* ② 打开异步通知 */
	int flags = fcntl(fd, F_GETFL);
	if (fcntl(fd, F_SETFL, flags | O_ASYNC) < 0) {
		perror("F_SETFL O_ASYNC");
		return 1;
	}

	printf("waiting SIGIO... (插拔杜邦线，Ctrl+C 退出)\n");
	for (;;)
		pause();          /* 睡眠直到任意信号到来 */

	return 0;
}