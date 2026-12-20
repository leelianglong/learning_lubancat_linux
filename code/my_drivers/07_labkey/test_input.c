/* test_input.c — 读 /dev/input/eventX，打印 type/code/value */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>

int main(int argc, char **argv)
{
	struct input_event ev;
	int fd;

	if (argc != 2) {
		fprintf(stderr, "usage: %s /dev/input/eventX\n", argv[0]);
		return 1;
	}
	fd = open(argv[1], O_RDONLY);
	if (fd < 0) { perror("open"); return 1; }
	for (;;) {
		if (read(fd, &ev, sizeof(ev)) != sizeof(ev)) { perror("read"); break; }
		printf("type=%u code=%u value=%d\n", ev.type, ev.code, ev.value);
	}
	close(fd);
	return 0;
}
