/*
 * torn_terminal.c - for LD_PRELOAD (test_cli.py): what happens about once in
 * 500 times when Ctrl-C is typed behind a text.  The terminal sends the signal,
 * then forgets the text in two steps; a pselect() that looks between them says
 * that there is a line, before it lets the signal in, and there is none.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <signal.h>
#include <sys/select.h>
#include <unistd.h>

int pselect(int n, fd_set *in, fd_set *out, fd_set *error, const struct timespec *limit, const sigset_t *mask)
{
    static int (*real)(int, fd_set *, fd_set *, fd_set *, const struct timespec *, const sigset_t *);
    static int torn;
    sigset_t waiting;

    if (!real)
        real = (int (*)(int, fd_set *, fd_set *, fd_set *, const struct timespec *, const sigset_t *))
               dlsym(RTLD_NEXT, "pselect");
    if (!torn && n > 0 && in && FD_ISSET(n - 1, in) && isatty(n - 1) && mask)
    {
        int ms = 0;

        torn = 1;
        do                                      /* the first thing typed is Ctrl-C */
            usleep(1000);
        while (++ms < 10000 && sigpending(&waiting) == 0 && !sigismember(&waiting, SIGINT));
        return 1;
    }
    return real(n, in, out, error, limit, mask);
}
