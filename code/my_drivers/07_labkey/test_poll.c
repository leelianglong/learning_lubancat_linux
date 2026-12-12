#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>

int main(void)
{
    int fd = open("/dev/labkey", O_RDONLY);
    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    char buf[32];

    if (fd < 0) { 
        perror("open"); return 1;
    }

    for (;;) {
        int ret = poll(&pfd, 1, 5000);

        if (ret < 0) { 
            perror("poll"); break; 
        }
        if (ret == 0) { 
            printf("[timeout] 5 秒无事件\n"); continue; 
        }

        int n = read(fd, buf, sizeof(buf) - 1);
        if (n > 0) { 
            buf[n] = 0; printf("[event] %s", buf); 
        }
    }
    close(fd);
    return 0;
}
