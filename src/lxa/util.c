#include "util.h"

#include <stdbool.h>
#include <stdarg.h>
#include <assert.h>
#include <fcntl.h>
#include <pthread.h>

#define LXA_LOG_FILENAME "lxa.log"

FILE    *g_logf                          = NULL;
bool     g_debug                         = false;
bool     g_verbose                       = false;
bool     g_library_mode                  = false;

static pthread_mutex_t g_log_mutex;
static pthread_once_t g_log_mutex_once = PTHREAD_ONCE_INIT;
static __thread bool g_log_line_locked = false;

static void init_log_mutex(void)
{
    pthread_mutexattr_t attr;

    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_log_mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}

static void lock_log_output(void)
{
    pthread_once(&g_log_mutex_once, init_log_mutex);
    pthread_mutex_lock(&g_log_mutex);
}

static void unlock_log_output(void)
{
    pthread_mutex_unlock(&g_log_mutex);
}

/* Besides the log file: liblxa's users read stdout, on the command line
 * stdout belongs to the Amiga program (Phase 276). */
static FILE *echo_to(int lvl)
{
    if (g_library_mode)
        return lvl || g_debug ? stdout : NULL;
    return g_debug || (lvl && g_verbose) ? stderr : NULL;
}

void lputc (int lvl, char ch)
{
    FILE *echo = echo_to(lvl);

    if (!g_log_line_locked)
    {
        lock_log_output();
        g_log_line_locked = true;
    }

    if (g_logf)
    {
        fprintf (g_logf, "%c", ch);
        if (ch==10)
            fflush (g_logf);
    }

    if (echo)
    {
        fputc (ch, echo); fflush (echo);
    }

    if (ch == '\n')
    {
        g_log_line_locked = false;
        unlock_log_output();
    }
}

void lputs (int lvl, const char *s)
{
    FILE *echo = echo_to(lvl);

    lock_log_output();

    if (g_logf)
    {
        fprintf (g_logf, "%s", s);
        fflush (g_logf);
    }

    if (echo)
    {
        fputs (s, echo); fflush (echo);
    }

    unlock_log_output();
}

void vlprintf (int level, const char *format, va_list ap)
{
    char buf[1024];
    vsnprintf (buf, 1024, format, ap);
    lputs (level, buf);
}

void lprintf (int level, const char *format, ...)
{
    va_list ap;

    va_start (ap, format);
    vlprintf (level, format, ap);
    va_end(ap);
}

void lxa_error(const char *format, ...)
{
    char buf[32768] = "lxa: ";  /* a line may name many files */
    int len = 5, n;
    va_list ap;

    va_start (ap, format);
    n = vsnprintf (buf + len, sizeof(buf) - len - 1, format, ap);
    va_end(ap);
    len = n < (int)sizeof(buf) - len - 2 ? len + n : (int)sizeof(buf) - 2;
    buf[len] = '\n';
    buf[len + 1] = 0;
    lputs (LOG_ERROR, buf);
    if (!echo_to(LOG_ERROR))
        fputs (buf, stderr);
}

/* Programs calculate the bytes that are free in 32 bits with a sign, and refuse to save
 * when that is negative or small (BeckerText II; probe dos/infosize).  A disk larger
 * than that is one of 2 GB here, with as much free as there is, 2 GB at most. */
void disk_blocks(uint64_t blocks, uint64_t avail, uint64_t unit, uint32_t *total, uint32_t *used)
{
    const uint64_t most = INT32_MAX / DISK_BLOCK;

    blocks = blocks * unit / DISK_BLOCK;
    avail = avail * unit / DISK_BLOCK;
    if (blocks > most)
        blocks = most;
    if (avail > blocks)
        avail = blocks;
    *total = (uint32_t)blocks;
    *used = (uint32_t)(blocks - avail);
}

bool util_log_to(const char *path)
{
    /* O_APPEND: two lxa at the same time (make -j) share the file */
    int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);

    g_logf = fd < 0 ? NULL : fdopen (fd, "a");
    return g_logf != NULL;
}

void util_init(void)
{
    // logging
    g_logf = fopen (LXA_LOG_FILENAME, "w");
    assert (g_logf);
}

void util_shutdown(void)
{
    if (g_logf)
    {
        fclose(g_logf);
        g_logf = NULL;
    }

    g_debug = false;
}
