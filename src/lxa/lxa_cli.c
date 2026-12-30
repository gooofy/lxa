/*
 * lxa_cli.c - lxa as a command line tool (Phase 276), see lxa_cli.h
 */

#include "lxa_internal.h"
#include "lxa_cli.h"
#include "lxa_clip.h"
#include "lxa_vclock.h"
#include "lxa_rtg_host.h"
#include "lxa_ndk_offsets.h"

#define TASK_STATE      15          /* tc_State */
#define TASK_NAME       10
#define TS_RUN          2
#define TASK_SIGRECVD   26          /* tc_SigRecvd */
#define TASK_TYPE       8
#define NT_PROCESS      13
#define PROCESS_CLI     172         /* pr_CLI */
#define CLI_COMMANDNAME 16          /* cli_CommandName */
#define EXECBASE_DISPCOUNT 284
#define EXECBASE_INTVECTS 84        /* IntVects[16]: iv_Data, iv_Code, iv_Node */
#define INTERRUPT_CODE  18          /* is_Code */
#define RETURN_FAIL     20
#define BREAK_C         0x1000      /* SIGBREAKF_CTRL_C */
#define IMPATIENT_MS    1000        /* two Ctrl-C within this time end lxa */
#define DEAD_US         1000000     /* nothing happens for so long after a crash, or the program's end */

extern bool g_program_exited, g_program_loaded;     /* lxa_dispatch.c */

static volatile sig_atomic_t s_break;       /* a Ctrl-C to deliver */
static volatile sig_atomic_t s_end;         /* the signal that ends lxa */
static volatile sig_atomic_t s_at_prompt;   /* the debugger waits for a line; 2: a Ctrl-C has come */
static uint32_t s_main_task;
static bool     s_crashed;                  /* the program */
static bool     s_task_crashed;             /* any; the others may go on */
static bool     s_dead;                     /* nothing can happen any more */
static bool     s_no_directory;
static bool     s_output_lost;
static char     s_missing[256];             /* devices */

/* -- which program ------------------------------------------------------- */

static bool is_file(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* what LoadSeg() takes: a hunk file */
static bool is_program(const char *path)
{
    uint8_t head[4];
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    bool ok = fd >= 0 && read(fd, head, 4) == 4 && memcmp(head, "\0\0\3\363", 4) == 0;

    if (fd >= 0)
        close(fd);
    return ok;
}

/* The Amiga name of a Linux file.  A directory outside every volume becomes
 * the volume PROG:, so that the names the program makes from PROGDIR: work;
 * also one with a colon in its name, which no Amiga name can have. */
bool lxa_cli_amiga_name(const char *path, char *name, size_t size)
{
    char real[PATH_MAX], dir[PATH_MAX];

    if (!realpath(path, real))
        return false;
    if (vfs_path_to_amiga(real, name, size) && !strchr(strchr(name, ':') + 1, ':'))
        return true;
    snprintf(dir, sizeof(dir), "%s", real);
    *strrchr(dir, '/') = 0;
    if (!vfs_add_drive("PROG", dir))
        return false;
    snprintf(name, size, "PROG:%s", strrchr(real, '/') + 1);
    return true;
}

int lxa_cli_find_program(const char *arg, char *name, size_t size)
{
    /* where the AmigaDOS shell looks for a name, then SYS: */
    static const char *const places[] = {"CWD:", "C:", "SYS:"};
    char path[PATH_MAX], amiga[PATH_MAX];
    bool has_dir = strchr(arg, '/') != NULL, data = false;

    if (has_dir && is_file(arg))
    {
        if (lxa_cli_amiga_name(arg, name, size))
            return 0;
    }
    else if (strchr(arg, ':'))
    {
        if (vfs_resolve_path(arg, path, sizeof(path)) && is_file(path))
        {
            snprintf(name, size, "%s", arg);
            return 0;
        }
    }
    else if (arg[0] != '/')
        for (int i = has_dir ? 2 : 0; i < 3; i++)
        {
            snprintf(amiga, sizeof(amiga), "%s%s", places[i], arg);
            if (!vfs_resolve_path(amiga, path, sizeof(path)) || !is_file(path))
                continue;
            /* data in the project may have the name of a command */
            if (is_program(path))
                return lxa_cli_amiga_name(path, name, size) ? 0 : LXA_EXIT_NOT_FOUND;
            data = true;
        }
    if (data)
    {
        lxa_error("%s: not an Amiga program", arg);
        return LXA_EXIT_NO_PROGRAM;
    }
    lxa_error("%s: program not found", arg);
    return LXA_EXIT_NOT_FOUND;
}

/* -- signals --------------------------------------------------------------- */

static void on_signal(int sig)
{
    static struct timespec last;
    struct timespec now;
    bool soon;

    clock_gettime(CLOCK_MONOTONIC, &now);
    soon = last.tv_sec && (now.tv_sec - last.tv_sec) * 1000 + (now.tv_nsec - last.tv_nsec) / 1000000 < IMPATIENT_MS;
    if (s_end)
    {
        /* timeout(1) sends the same one twice.  Otherwise: lxa is ending
         * already, and does not get on. */
        if (sig == s_end && soon)
            return;
        _exit(128 + sig);
    }
    last = now;
    if (sig != SIGINT)
        s_end = sig;
    else
    {
        if ((s_break && !s_at_prompt) || soon)
            s_end = sig;
        s_break = 1;
        if (s_at_prompt)
            s_at_prompt = 2;
    }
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
    if (!s_break || s_end || !g_program_loaded)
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

void lxa_cli_at_prompt(bool waits)
{
    s_at_prompt = waits;
}

bool lxa_cli_prompt_again(void)
{
    bool again = s_at_prompt == 2 && !s_end;

    if (again)
        s_at_prompt = 1;
    return again;
}

bool lxa_cli_signaled(void)
{
    return s_end;
}

bool lxa_cli_must_end(void)
{
    /* nobody is there to break */
    if (s_break && (!g_program_loaded || g_program_exited || s_crashed))
        s_end = SIGINT;
    return s_end || s_dead || s_no_directory;
}

/* -- the end ----------------------------------------------------------------- */

uint32_t lxa_cli_address_offset(void)
{
    /* mktemp() mostly takes the last three decimal digits, or the three
     * before the last one: steps of 16 change both */
    return g_library_mode || vclock_deterministic() ? 0 : (uint32_t)getpid() % 625 * 16;
}

void lxa_cli_loaded(uint32_t task)
{
    s_main_task = task;
}

void lxa_cli_crashed(uint32_t task, bool everything)
{
    s_task_crashed = true;
    if (everything || task == s_main_task)
        s_crashed = true;
}

/* a Shell's process runs its commands; the first process runs the program
 * under a name of lxa's own */
const char *lxa_cli_task_name(uint32_t task)
{
    static char name[256];
    uint32_t cli = task && m68k_read_memory_8(task + TASK_TYPE) == NT_PROCESS
                 ? m68k_read_memory_32(task + PROCESS_CLI) << 2 : 0;
    uint32_t bstr = cli ? m68k_read_memory_32(cli + CLI_COMMANDNAME) << 2 : 0;
    uint32_t own = task ? m68k_read_memory_32(task + TASK_NAME) : 0;
    int len = bstr ? m68k_read_memory_8(bstr) : 0;

    for (int i = 0; i < len; i++)
        name[i] = (char)m68k_read_memory_8(bstr + 1 + i);
    name[len] = 0;
    if (task && task == s_main_task)
    {
        const char *file = strrchr(g_loadfile, '/') ? strrchr(g_loadfile, '/') : strchr(g_loadfile, ':');

        if (!len || strcasecmp(name, g_loadfile) == 0 || (file && strcasecmp(name, file + 1) == 0))
            return g_loadfile;
    }
    return len ? name : own ? _mgetstr(own) : "?";
}

/* Which task has added an interrupt server, the interrupt of a CIA timer or an
 * input handler.  The servers are looked up in exec's lists; the others count
 * as long as they are here. */
static struct server
{
    uint32_t server, task;
    bool waker;
} *s_servers;
static size_t s_num_servers;

static void note_server(uint32_t server, bool waker)
{
    uint32_t task = m68k_read_memory_32(m68k_read_memory_32(4) + EXECBASE_THISTASK);
    struct server *more;
    size_t i;

    if (g_library_mode)
        return;
    for (i = 0; i < s_num_servers && s_servers[i].server != server; i++)
        ;
    if (i == s_num_servers)
    {
        more = realloc(s_servers, (i + 1) * sizeof(*more));
        if (!more)
            return;
        s_servers = more;
        s_num_servers++;
    }
    s_servers[i] = (struct server){server, task, waker};
}

void lxa_cli_server(uint32_t server)
{
    note_server(server, false);
}

void lxa_cli_waker(uint32_t interrupt, bool added)
{
    if (added)
        note_server(interrupt, true);
    else
        for (size_t i = 0; i < s_num_servers; i++)
            if (s_servers[i].server == interrupt)
                s_servers[i].waker = false;
}

/* The interrupt of a CIA timer comes when the timer says so, and an input
 * handler sees input.device's timer events: either may signal a task.  A handler
 * that ramlib has added is a library's (commodities'): it only passes on what
 * the user does. */
static bool has_wakers(void)
{
    for (size_t i = 0; i < s_num_servers; i++)
        if (s_servers[i].waker && !lxa_is_held_task(s_servers[i].task))
            return true;
    return false;
}

static bool in_rom(uint32_t address)
{
    return address >= ROM_START && address <= ROM_END;
}

static bool is_of_held_task(uint32_t server)
{
    for (size_t i = 0; i < s_num_servers; i++)
        if (s_servers[i].server == server)
            return lxa_is_held_task(s_servers[i].task);
    return false;
}

/* An interrupt server may signal a task, its own above all: that of a crashed
 * task does not count, nor does exec's own, which counts the turns. */
static bool has_interrupt_servers(uint32_t sysbase)
{
    static const int chains[] = {3, 4, 5, 13};  /* INTB_PORTS, INTB_COPER, INTB_VERTB, INTB_EXTER */

    for (size_t i = 0; i < sizeof(chains) / sizeof(chains[0]); i++)
    {
        int guard = 0;      /* the program may have damaged the list */
        uint32_t node = m68k_read_memory_32(m68k_read_memory_32(sysbase + EXECBASE_INTVECTS + 12 * chains[i]));
        uint32_t next;

        for (; (next = m68k_read_memory_32(node)) && guard < 1024; node = next, guard++)
            if (!is_of_held_task(node) && !in_rom(m68k_read_memory_32(node + INTERRUPT_CODE)))
                return true;
    }
    return false;
}

static bool can_wake_up(void)
{
    uint32_t sysbase = m68k_read_memory_32(4);
    uint32_t task = m68k_read_memory_32(sysbase + EXECBASE_THISTASK);
    static uint32_t dispatched;
    uint32_t count = m68k_read_memory_32(sysbase + EXECBASE_DISPCOUNT);
    bool ran = count != dispatched && task && !lxa_is_held_task(task);

    dispatched = count;
    /* a task that ran since the last look, or runs */
    if (ran || (task && m68k_read_memory_8(task + TASK_STATE) == TS_RUN))
        return true;
    if (!is_list_empty(sysbase + EXECBASE_TASKREADY) || sound_busy() || has_interrupt_servers(sysbase) ||
        has_wakers())
        return true;
    if ((display_available() && display_in_use()) || clip_watched())
        return true;
    for (int i = 0; i < MAX_TIMER_REQUESTS; i++)
        if (g_timer_queue[i].in_use && !lxa_is_held_task(g_timer_queue[i].wakes))
            return true;
    for (int i = 0; i < MAX_NOTIFY_REQUESTS; i++)
        if (g_notify_requests[i].in_use)
            return true;
    return false;
}

void lxa_cli_idle(void)
{
    static uint64_t since;

    /* The program has ended.  What it has left running goes on, also when it only
     * waits for Ctrl-C.  But a device or library may have left a plain task that
     * waits for its next request, and none will come. */
    if (g_library_mode || (!s_task_crashed && !g_program_exited))
        return;
    if (!since || can_wake_up() || (!s_task_crashed && other_processes_running()))
        since = vclock_now_us() + 1;
    else if (vclock_now_us() + 1 - since >= DEAD_US)
    {
        s_dead = true;
        s_crashed = s_crashed || s_task_crashed;
    }
}

/* -- what the Amiga program does not tell ------------------------------------ */

void lxa_cli_no_directory(const char *why)
{
    lxa_error("cannot use the current directory: %s", why);
    s_no_directory = true;
}

void lxa_cli_write_failed(int fd)
{
    static char last[PATH_MAX];
    char link[32], path[PATH_MAX];
    int error = errno;
    ssize_t n;

    if (g_library_mode || (error != ENOSPC && error != EDQUOT && error != EFBIG && error != EIO))
        return;
    s_output_lost = true;
    snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
    n = readlink(link, path, sizeof(path) - 1);
    path[n < 0 ? 0 : n] = 0;
    if (!*last || strcmp(last, path) != 0)      /* once for each file */
    {
        snprintf(last, sizeof(last), "%s", *path ? path : "?");
        lxa_error("cannot write %s%s: %s", fd == STDOUT_FILENO ? "the output " : "", last, strerror(error));
    }
    errno = error;      /* the caller tells the program */
}

void lxa_cli_alert(uint32_t number)
{
    /* exec/alerts.h */
    static const char *const causes[] = {
        NULL, "no memory", "cannot make a library", "cannot open a library", "cannot open a device",
        "cannot open a resource", "I/O error", "no signal", "bad parameter", "cannot close a library",
        "cannot close a device", "cannot create a process"};
    static const char *const libraries[] = {
        NULL, "exec", "graphics", "layers", "intuition", "math", NULL, "dos", "ram", "icon", "expansion", "diskfont",
        "utility", "keymap"};
    unsigned cause = (number >> 16) & 0xff, object = number & 0xffff;
    char what[80] = "";

    if (g_library_mode)
        return;
    if (cause < sizeof(causes) / sizeof(causes[0]) && causes[cause])
    {
        snprintf(what, sizeof(what), " (%s", causes[cause]);
        if (cause == 3 && object > 0x8000 && object < 0x8000 + sizeof(libraries) / sizeof(libraries[0]) &&
            libraries[object - 0x8000])
            snprintf(what + strlen(what), sizeof(what) - strlen(what), ": %s.library", libraries[object - 0x8000]);
        strcat(what, ")");
    }
    lxa_error("%s: %s %08X%s", lxa_cli_task_name(m68k_read_memory_32(m68k_read_memory_32(4) + EXECBASE_THISTASK)),
              number & 0x80000000 ? "guru, alert" : "alert", number, what);
}

/* Is `name` new in `list`, names with a blank behind each?  Then it is added.
 * A full list takes none, and nothing is told any more. */
static bool first_time(char *list, size_t size, const char *name)
{
    size_t len = strlen(name);

    for (const char *p = list; (p = strstr(p, name)); p += len)
        if ((p == list || p[-1] == ' ') && p[len] == ' ')
            return false;
    if (strlen(list) + len + 2 > size)
        return false;
    strcat(strcat(list, name), " ");
    return true;
}

static bool in_liblist(const char *name)
{
    uint32_t node = m68k_read_memory_32(m68k_read_memory_32(4) + OFF_EB_LIBLIST);

    for (; node && m68k_read_memory_32(node); node = m68k_read_memory_32(node))
        if (m68k_read_memory_32(node + TASK_NAME) && !strcmp(_mgetstr(m68k_read_memory_32(node + TASK_NAME)), name))
            return true;
    return false;
}

/* Libraries that programs of others need and seldom bring along */
static const struct { const char *name, *aminet; } s_known[] = {
    { "arp.library",         "text/edit/vim53rt" },
    { "bgui.library",        "dev/gui/bgui" },
    { "powerpacker.library", "util/libs/pplib16" },
    { "req.library",         "util/libs/ReqLib28" },
    { "reqtools.library",    "util/libs/ReqToolsUsr" },
};

/* A program has asked for a library that is not lxa's and did not get it.
 * Whether it can do without nobody knows, and some ask for several: one line,
 * which tells what to do if it cannot, and a short one for each further
 * library.  Nothing about classes, modules and the like, which are asked for on
 * the off chance (gadgets/bgui_bar.gadget). */
static void tell_missing_library(const char *file)
{
    static char told[1024], before[2 * PATH_MAX + 512];
    uint32_t task = m68k_read_memory_32(m68k_read_memory_32(4) + EXECBASE_THISTASK);
    bool process = m68k_read_memory_8(task + TASK_TYPE) == NT_PROCESS && m68k_read_memory_32(task + PROCESS_CLI);
    const char *who = process ? lxa_cli_task_name(task) : g_loadfile;       /* else a helper of the program's */
    const char *end = strrchr(file, '.'), *aminet = "", *link = "";
    char amiga[80], path[PATH_MAX], places[sizeof(before)];
    int len, start;

    for (const char *c = file; *c; c++)
        if (*c <= ' ' || *c > '~')
            return;
    if (!end || end == file || strcasecmp(end, ".library"))
        return;
    snprintf(amiga, sizeof(amiga), "LIBS:%s", file);
    if (vfs_resolve_path(amiga, path, sizeof(path)) && is_file(path))
    {
        if (first_time(told, sizeof(told), file))
            lxa_error("%s is too old for %s, or damaged", path, who);
        return;
    }
    /* one of the ROM's, or the program's own, and not in that version */
    if (in_liblist(file) || !first_time(told, sizeof(told), file))
        return;

    /* A program that a shell runs does not get the drawer beside it, and nobody
     * puts one into C:. */
    start = len = snprintf(places, sizeof(places), ". If %.200s needs it, put it into ", who);
    for (int all = who != g_loadfile || !strncasecmp(g_loadfile, "C:", 2); all < 2; all++)
        if (vfs_library_drawer(!all, path, sizeof(path)))
            len += sprintf(places + len, "%s%s", len > start ? " or, for all programs, into " : "", path);
    for (size_t i = 0; i < sizeof(s_known) / sizeof(s_known[0]); i++)
        if (!strcasecmp(file, s_known[i].name))
        {
            aminet = s_known[i].aminet;
            link = "; it is on https://aminet.net/package/";
        }
    lxa_error("%s is not there%s%s%s", file, len == start ? "" : strcmp(places, before) ? places : " either", link, aminet);
    strcpy(before, places);
}

void lxa_cli_no_library(const char *name)
{
    static char told[256];
    const char *file = strrchr(name, '/') ? strrchr(name, '/') + 1 : strchr(name, ':') ? strchr(name, ':') + 1 : name;
    char amiga[80], path[PATH_MAX], found[PATH_MAX];
    bool device = vfs_is_device_name(name);
    size_t len = strlen(s_missing);

    if (g_library_mode || strlen(name) >= 64)
        return;

    /* A system directory of the user's own, or one lxa does not update, may lack
     * a library that lxa once had in its ROM.  Few programs say what that means:
     * without diskfont.library all fonts look like topaz.  IPrefs asks for that
     * one before the program starts, if the preferences name a font. */
    if ((g_program_loaded || !strcmp(name, "diskfont.library")) && vfs_own_library(name, path, sizeof(path)))
    {
        const char *drawer = device ? "DEVS" : "LIBS";

        snprintf(amiga, sizeof(amiga), "%s:%s", drawer, name);
        if (first_time(told, sizeof(told), name) && (!vfs_resolve_path(amiga, found, sizeof(found)) || !is_file(found)))
        {
            if (!rtg_enabled() && (!strcmp(name, "Picasso96API.library") || !strcmp(name, "cybergraphics.library")))
                lxa_error("%s needs a graphics board: use --rtg", name);
            else
                lxa_error("%s: has no %s; the one that comes with lxa is in %s", drawer, name, path);
        }
    }
    else if (g_program_loaded && !device && !vfs_own_library(file, path, sizeof(path)))
        tell_missing_library(file);

    /* devices are told of at the end, if the program gives up */
    if (device && g_program_loaded && !strstr(s_missing, name) && len + strlen(name) + 3 <= sizeof(s_missing))
        sprintf(s_missing + len, "%s%s", len ? ", " : "", name);
}

static bool is_lxas(uint32_t seglist)
{
    int guard = 0;

    for (uint32_t seg = seglist << 2; seg && guard < 64; seg = m68k_read_memory_32(seg) << 2, guard++)
    {
        uint32_t size = m68k_read_memory_32(seg - 4);
        const void *data = size > 8 ? lxa_ram_ptr(seg + 4, size - 8) : NULL;

        if (data && vfs_is_lxas(data, size - 8))
            return true;
    }
    return false;
}

/* What DEVS: has is loaded, as on 3.1, and that may be a Workbench's: then the
 * user should know why nothing is printed or pasted. */
void lxa_cli_device_file(const char *path, uint32_t seglist)
{
    static char told[256];
    const char *name = path, *p;
    char own[PATH_MAX], file[PATH_MAX];

    if ((p = strrchr(name, ':')))
        name = p + 1;
    if ((p = strrchr(name, '/')))
        name = p + 1;
    if (g_library_mode || strlen(name) >= 64 || strstr(told, name) || strlen(told) + strlen(name) + 2 > sizeof(told) ||
        !vfs_own_library(name, own, sizeof(own)) || is_lxas(seglist))
        return;
    strcat(strcat(told, name), " ");
    if (!strchr(path, ':') || !vfs_resolve_path(path, file, sizeof(file)))
        snprintf(file, sizeof(file), "%s", path);
    lxa_error("%s is not lxa's own but %s: %s", name, file,
              !strcmp(name, "clipboard.device") ? "the clipboard is not shared with Linux"
                                                : "it is made for an Amiga's hardware, which lxa does not have");
}

/* -- the exit code ------------------------------------------------------------ */

int lxa_cli_exit_code(int program_rc)
{
    if (s_end)
        return 128 + s_end;
    if (s_no_directory)
        return LXA_EXIT_FAILED;
    if (s_crashed)
        return LXA_EXIT_CRASHED;
    if (g_program_exited && !g_program_loaded)
    {
        lxa_error("%s: not an Amiga program", g_loadfile);
        return LXA_EXIT_NO_PROGRAM;
    }
    /* many programs only ask whether a device is there; this one gave up */
    if (*s_missing && (program_rc < 0 || program_rc >= RETURN_FAIL))
        lxa_error("%s could not open %s", g_loadfile, s_missing);
    /* 3.1's Type and others return 0 all the same: there a requester tells */
    if (s_output_lost && program_rc == 0)
        return LXA_EXIT_FAILED;
    /* only the low byte would arrive: 256 must not look like success */
    return program_rc < 0 || program_rc > 255 ? 255 : program_rc;
}
