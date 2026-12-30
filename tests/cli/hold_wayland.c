/*
 * hold_wayland.c - for LD_PRELOAD (test_clipboard.py): as long as the file
 * $HOLD_WAYLAND is there, the program gets nothing from the compositor, as if
 * its events were still on their way.  With $REFUSE_WAYLAND the compositor gets
 * no wl_data_device.set_selection, as if it had refused each.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int is_compositor(int fd)
{
    struct sockaddr_un other = {0};
    socklen_t size = sizeof(other) - 1;

    return fd >= 0 && getpeername(fd, (struct sockaddr *)&other, &size) == 0 && other.sun_family == AF_UNIX &&
           strstr(other.sun_path, "/wayland-");
}

static int held(int fd)
{
    const char *hold = getenv("HOLD_WAYLAND");
    int error = errno;
    int is = hold && access(hold, F_OK) == 0 && is_compositor(fd);

    errno = error;
    return is;
}

/* Requests are: object, size << 16 | number, arguments.  libwayland sends whole
 * ones, in one or two pieces. */
ssize_t sendmsg(int fd, const struct msghdr *message, int flags)
{
    static ssize_t (*real)(int, const struct msghdr *, int);
    static const char manager[] = "wl_data_device_manager";
    static uint32_t managers[20], devices[20];
    static unsigned n_managers, n_devices;
    uint32_t in[16384], out[16384];
    size_t size = 0, kept = 0;
    struct msghdr m = *message;
    struct iovec all = {out, 0};
    ssize_t sent;

    if (!real)
        real = dlsym(RTLD_NEXT, "sendmsg");
    if (!getenv("REFUSE_WAYLAND") || !is_compositor(fd))
        return real(fd, message, flags);
    for (size_t i = 0; i < message->msg_iovlen; i++)
    {
        if (size + message->msg_iov[i].iov_len > sizeof(in))
            abort();
        memcpy((char *)in + size, message->msg_iov[i].iov_base, message->msg_iov[i].iov_len);
        size += message->msg_iov[i].iov_len;
    }
    for (uint32_t *r = in; (char *)r < (char *)in + size; r += r[1] >> 18)
    {
        int refused = 0;

        if ((r[1] & 0xffff) == 0 && r[1] >> 16 > 16 + sizeof(manager) && strcmp((char *)(r + 4), manager) == 0)
            managers[n_managers++ % 20] = r[(r[1] >> 18) - 1];          /* wl_registry.bind */
        for (int i = 0; i < 20 && r[1] == (16 << 16 | 1); i++)
            if (managers[i] && r[0] == managers[i])
                devices[n_devices++ % 20] = r[2];                       /* get_data_device */
            else if (devices[i] && r[0] == devices[i])
                refused = 1;                                            /* set_selection */
        if (!refused)
        {
            memcpy(out + kept, r, r[1] >> 16);
            kept += r[1] >> 18;
        }
    }
    all.iov_len = kept * 4;
    m.msg_iov = &all;
    m.msg_iovlen = 1;
    sent = kept ? real(fd, &m, flags) : 0;
    if (sent >= 0 && (size_t)sent != kept * 4)
        abort();
    return sent < 0 ? sent : (ssize_t)size;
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
