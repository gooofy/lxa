/*
 * hold_wayland.c - for LD_PRELOAD (test_clipboard.py): as long as the file
 * $HOLD_WAYLAND is there, the program gets nothing from the compositor, as if
 * its events were still on their way.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int held(int fd)
{
    struct sockaddr_un other = {0};
    socklen_t size = sizeof(other) - 1;
    const char *hold = getenv("HOLD_WAYLAND");
    int error = errno;
    int is = hold && fd >= 0 && access(hold, F_OK) == 0 && getpeername(fd, (struct sockaddr *)&other, &size) == 0 &&
             other.sun_family == AF_UNIX && strstr(other.sun_path, "/wayland-");

    errno = error;
    return is;
}

ssize_t recvmsg(int fd, struct msghdr *message, int flags)
{
    static ssize_t (*real)(int, struct msghdr *, int);

    if (!real)
        real = dlsym(RTLD_NEXT, "recvmsg");
    if (held(fd))
    {
        errno = EAGAIN;
        return -1;
    }
    return real(fd, message, flags);
}

int poll(struct pollfd *p, nfds_t n, int ms)
{
    static int (*real)(struct pollfd *, nfds_t, int);

    if (!real)
        real = dlsym(RTLD_NEXT, "poll");
    while (n == 1 && p->events & POLLIN && held(p->fd))
    {
        p->revents = 0;
        if (ms == 0)
            return 0;
        usleep(1000);
        if (ms > 0)
            ms--;
    }
    return real(p, n, ms);
}
