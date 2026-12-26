/*
 * lxa_cli.c - lxa as a command line tool (Phase 276), see lxa_cli.h
 */

#include "lxa_internal.h"
#include "lxa_cli.h"

#define TASK_SIGRECVD   26          /* tc_SigRecvd */
#define BREAK_C         0x1000      /* SIGBREAKF_CTRL_C */
#define IMPATIENT_MS    1000        /* two Ctrl-C within this time end lxa */

extern bool g_program_exited, g_program_loaded;     /* lxa_dispatch.c */

static volatile sig_atomic_t s_break;       /* a Ctrl-C to deliver */
static volatile sig_atomic_t s_end;         /* the signal that ends lxa */
static uint32_t s_main_task;
static bool     s_crashed;

/* -- which program ------------------------------------------------------- */

static bool is_file(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* The Amiga name of a Linux file.  A directory outside every volume becomes
 * the volume PROG:, so that the names the program makes from PROGDIR: work. */
static bool amiga_name(const char *path, char *name, size_t size)
{
    char real[PATH_MAX], dir[PATH_MAX];

    if (!realpath(path, real))
        return false;
    if (vfs_path_to_amiga(real, name, size))
        return true;
    snprintf(dir, sizeof(dir), "%s", real);
    *strrchr(dir, '/') = 0;
    return vfs_add_drive("PROG", dir) && vfs_path_to_amiga(real, name, size);
}

bool lxa_cli_find_program(const char *arg, char *name, size_t size)
{
    /* where the AmigaDOS shell looks for a name, then SYS: */
    static const char *const places[] = {"CWD:", "C:", "SYS:"};
    char path[PATH_MAX], amiga[PATH_MAX];
    bool has_dir = strchr(arg, '/') != NULL;

    if (strchr(arg, ':'))
    {
        if (vfs_resolve_path(arg, path, sizeof(path)) && is_file(path))
        {
            snprintf(name, size, "%s", arg);
            return true;
        }
    }
    else
    {
        if (has_dir && is_file(arg))
            return amiga_name(arg, name, size);
        if (arg[0] != '/')
            for (int i = has_dir ? 2 : 0; i < 3; i++)
            {
                snprintf(amiga, sizeof(amiga), "%s%s", places[i], arg);
                if (vfs_resolve_path(amiga, path, sizeof(path)) && is_file(path))
                    return amiga_name(path, name, size);
            }
    }
    lxa_error("%s: program not found", arg);
    return false;
}

/* -- signals --------------------------------------------------------------- */

static void on_signal(int sig)
{
    static struct timespec last;
    struct timespec now;
    long ms;

    if (s_end)              /* ending already, and it does not get on */
        _exit(128 + sig);
    if (sig != SIGINT)
    {
        s_end = sig;
        return;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    ms = (now.tv_sec - last.tv_sec) * 1000 + (now.tv_nsec - last.tv_nsec) / 1000000;
    if (s_break || (last.tv_sec && ms < IMPATIENT_MS))
        s_end = sig;
    s_break = 1;
    last = now;
}

void lxa_cli_catch_signals(void)
{
    static const int signals[] = {SIGINT, SIGTERM, SIGHUP};
    struct sigaction sa, old;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
    {
        /* what nohup or a shell's background job ignores stays ignored */
        if (sigaction(signals[i], NULL, &old) == 0 && old.sa_handler == SIG_IGN)
            continue;
        sigaction(signals[i], &sa, NULL);
    }
}

bool lxa_cli_take_break(void)
{
    if (!s_break || s_end)
        return false;
    /* the program has not looked at the last one yet */
    if (s_main_task && (m68k_read_memory_32(s_main_task + TASK_SIGRECVD) & BREAK_C))
    {
        s_end = SIGINT;
        return false;
    }
    s_break = 0;
    return true;
}

bool lxa_cli_must_end(void)
{
    /* nobody is left to break */
    if (s_break && (g_program_exited || s_crashed))
        s_end = SIGINT;
    return s_end != 0;
}

/* -- the end ----------------------------------------------------------------- */

void lxa_cli_loaded(uint32_t task)
{
    s_main_task = task;
}

void lxa_cli_crashed(uint32_t task, bool everything)
{
    if (everything || task == s_main_task)
        s_crashed = true;
}

/* the first process runs the program under a name of lxa's own */
const char *lxa_cli_task_name(uint32_t task, const char *name)
{
    return task && task == s_main_task ? g_loadfile : name;
}

int lxa_cli_exit_code(int program_rc)
{
    if (s_end)
        return 128 + s_end;
    if (s_crashed)
        return LXA_EXIT_CRASHED;
    if (g_program_exited && !g_program_loaded)
    {
        lxa_error("%s: not an Amiga program", g_loadfile);
        return LXA_EXIT_NO_PROGRAM;
    }
    /* only the low byte would arrive: 256 must not look like success */
    return program_rc < 0 || program_rc > 255 ? 255 : program_rc;
}
