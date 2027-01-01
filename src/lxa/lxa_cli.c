/*
 * lxa_cli.c - lxa as a command line tool (Phase 276), see lxa_cli.h
 */

#include "lxa_internal.h"
#include "lxa_cli.h"
#include "lxa_clip.h"
#include "lxa_vclock.h"
#include "lxa_rtg_host.h"
#include "lxa_ndk_offsets.h"

#ifdef __linux__
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>
#endif

#define TASK_STATE      15          /* tc_State */
#define TASK_NAME       10
#define TS_RUN          2
#define TASK_SIGRECVD   26          /* tc_SigRecvd */
#define TASK_TYPE       8
#define NT_PROCESS      13
#define PROCESS_CLI     172         /* pr_CLI */
#define PROCESS_CURRENTDIR 152      /* pr_CurrentDir */
#define PROCESS_HOMEDIR 188         /* pr_HomeDir */
#define PROCESS_SHELLPRIVATE 220    /* pr_ShellPrivate */
#define CLI_COMMANDNAME 16          /* cli_CommandName */
#define EXECBASE_DISPCOUNT 284
#define EXECBASE_INTVECTS 84        /* IntVects[16]: iv_Data, iv_Code, iv_Node */
#define INTERRUPT_CODE  18          /* is_Code */
#define RETURN_ERROR    10
#define RETURN_FAIL     20
#define TELL_US         1000000     /* so long a program may look for a library elsewhere */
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

/* The program has ended, or there is none yet: a break ends lxa. */
static bool nobody_to_break(void)
{
    return !g_program_loaded || g_program_exited || s_crashed;
}

bool lxa_cli_take_break(void)
{
    /* one for nobody is left to lxa_cli_must_end(): taken here, it would be lost */
    if (!s_break || s_end || nobody_to_break())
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

bool lxa_cli_break_waits(void)
{
    return s_break;
}

bool lxa_cli_signaled(void)
{
    return s_end;
}

bool lxa_cli_must_end(void)
{
    if (s_break && nobody_to_break())
        s_end = SIGINT;
    return s_end || s_dead || s_no_directory;
}

/* -- the end ----------------------------------------------------------------- */

/* mktemp() mostly takes the last three decimal digits, or the three before the
 * last one: steps of 16 change both, and after 125 the first ones come again */
#define ADDRESS_SLOTS   125

/* No two lxa of this user that run at the same time have the same, whatever
 * process IDs they get: each keeps a socket without a file, whose name nobody
 * else can take until it ends.  Only Linux has such names; elsewhere, as when
 * no socket can be had, the number comes from the process ID. */
static uint32_t address_slot(void)
{
    uint32_t pid = (uint32_t)getpid();
#ifdef __linux__
    struct sockaddr_un name = { .sun_family = AF_UNIX };
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    for (uint32_t i = 0; fd >= 0 && i < ADDRESS_SLOTS; i++)
    {
        uint32_t slot = (pid + i) % ADDRESS_SLOTS;
        int len = snprintf(name.sun_path + 1, sizeof(name.sun_path) - 1, "lxa-address-%u-%u", (unsigned)getuid(), slot);

        if (bind(fd, (struct sockaddr *)&name, offsetof(struct sockaddr_un, sun_path) + 1 + len) == 0)
            return slot;
        if (errno != EADDRINUSE)
            break;
    }
    if (fd >= 0)
        close(fd);
#endif
    return pid % ADDRESS_SLOTS;
}

uint32_t lxa_cli_address_offset(void)
{
    /* never so little that it fits into a hole between other blocks: with 16
     * bytes the addresses were the same as with none */
    return g_library_mode || vclock_deterministic() ? 0 : 1024 + address_slot() * 16;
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

/* Does a Shell run in `task`?  lxa's sets pr_ShellPrivate, and nobody else does
 * (sys/System/Shell.c); for Run, System() and Execute() there is one, too. */
static bool is_shell(uint32_t task)
{
    return m68k_read_memory_8(task + TASK_TYPE) == NT_PROCESS && m68k_read_memory_32(task + PROCESS_SHELLPRIVATE);
}

/* The name of a command says what runs in a process only where commands run: in
 * a Shell, and in the first process, which runs the program under a task name of
 * lxa's own.  Any other process with a CLI has the command name that its creator
 * chose, or the creator's (probe dos/cliname): there the task's name counts. */
const char *lxa_cli_task_name(uint32_t task)
{
    static char name[256];
    uint32_t cli = task && (task == s_main_task || is_shell(task)) ? m68k_read_memory_32(task + PROCESS_CLI) << 2 : 0;
    uint32_t bstr = cli ? m68k_read_memory_32(cli + CLI_COMMANDNAME) << 2 : 0;
    uint32_t own = task ? m68k_read_memory_32(task + TASK_NAME) : 0;
    const char *own_name = own ? _mgetstr(own) : NULL;      /* NULL also for a wild pointer */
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
    return len ? name : own_name ? own_name : "?";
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
    {
        uint32_t address = m68k_read_memory_32(node + TASK_NAME);
        const char *its = address ? _mgetstr(address) : NULL;

        if (its && !strcmp(its, name))
            return true;
    }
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

/* What could not be opened.  Many programs only ask, or look in one place after
 * the other, so nothing is told at once, and nothing at all when a library of
 * that name opens after all.  Else, about the well-known ones, what to do comes
 * after a second or when the program ends; about other libraries when it returns
 * 10 or more, about the rest (devices, classes, lxa's own in too high a version)
 * when it returns 20 or more. */
static struct missing
{
    char *name, *who;           /* as asked for; the program that did */
    char *place;                /* where it goes, "" if nobody knows; or the file that is no good */
    const char *aminet;
    enum { MISS_REST, MISS_PATH, MISS_LIBS, MISS_BAD } kind;    /* the higher, the more it helps */
    bool told;
    uint64_t due;
} s_missing[128];
static int s_num_missing;

/* `s` for the terminal; bytes above ASCII are no UTF-8 in an Amiga name */
static char *printable(const char *s, bool amiga)
{
    char *text = malloc(strlen(s) * 4 + 1), *p = text;

    for (; text && *s; s++)
    {
        uint8_t c = *s;

        if (c < ' ' || c == 127 || (amiga && c > 127))
            p += sprintf(p, "\\x%02x", c);
        else
            *p++ = c;
    }
    if (text)
        *p = 0;
    return text;
}

static const char *file_part(const char *name)
{
    const char *slash = strrchr(name, '/'), *colon = strrchr(name, ':');

    return slash ? slash + 1 : colon ? colon + 1 : name;
}

/* `name` as `task` means it, with its volume */
static bool full_name(uint32_t task, const char *name, char *full, size_t size)
{
    bool process = m68k_read_memory_8(task + TASK_TYPE) == NT_PROCESS;
    bool home = !strncasecmp(name, "PROGDIR:", 8);
    const char *dir, *colon = strchr(name, ':');
    size_t len;

    if (colon && colon != name && !home)
        return (size_t)snprintf(full, size, "%s", name) < size;
    dir = process ? _dos_lock_path(m68k_read_memory_32(task + (home ? PROCESS_HOMEDIR : PROCESS_CURRENTDIR))) : NULL;
    if (home)
        name += 8;
    if (!dir)
        return !home && (size_t)snprintf(full, size, "SYS:%s", name + (*name == ':')) < size;
    if (!vfs_path_to_amiga(dir, full, size))
        return false;
    if (*name == ':')
    {
        strchr(full, ':')[1] = 0;
        name++;
    }
    len = strlen(full);
    return (size_t)snprintf(full + len, size - len, "%s%s", full[len - 1] == ':' ? "" : "/", name) < size - len;
}

/* The Linux directory in which the file with this full name would be; a part
 * of it may not be there yet. */
static void place_of(const char *full, char *place, size_t size)
{
    char dir[PATH_MAX], path[PATH_MAX];
    struct stat st;
    size_t all = file_part(full) - full, len = all;

    if (all && full[all - 1] == '/')
        all = --len;
    for (;;)
    {
        snprintf(dir, sizeof(dir), "%.*s", (int)len, full);
        if (len && vfs_resolve_path(dir, path, sizeof(path)) && stat(path, &st) == 0 && S_ISDIR(st.st_mode))
        {
            size_t n = strlen(path);

            while (n > 1 && path[n - 1] == '/')
                path[--n] = 0;
            snprintf(place, size, "%s%s%.*s", path, len < all && full[len] != '/' ? "/" : "", (int)(all - len),
                     full + len);
            return;
        }
        if (!len || full[len - 1] == ':')
            break;
        while (len && full[len - 1] != '/' && full[len - 1] != ':')
            len--;
        if (len && full[len - 1] == '/')
            len--;
    }
    snprintf(place, size, "%.*s", (int)all, full);      /* no such volume */
}

/* The two places for all libraries.  The drawer beside the first program is in
 * LIBS:, for all processes that it makes, too.  A program that a shell runs does
 * not get one: when the first program is a Shell (the prompt), nobody does, and
 * nobody puts one into C:. */
static void two_places(bool of_shell, char *places, size_t size)
{
    char path[PATH_MAX];
    size_t len = 0;

    *places = 0;
    for (int all = of_shell || !strncasecmp(g_loadfile, "C:", 2); all < 2; all++)
        if (len < size && vfs_library_drawer(!all, path, sizeof(path)))
            len += snprintf(places + len, size - len, "%s%s", len ? " or, for all programs, into " : "", path);
}

static bool is_no_good(const char *full, char *path, size_t size)
{
    return vfs_resolve_path(full, path, size) && is_file(path);
}

static void hold_missing(const char *name)
{
    uint32_t task = m68k_read_memory_32(m68k_read_memory_32(4) + EXECBASE_THISTASK);
    bool process = m68k_read_memory_8(task + TASK_TYPE) == NT_PROCESS && m68k_read_memory_32(task + PROCESS_CLI);
    const char *who = process ? lxa_cli_task_name(task) : g_loadfile;       /* else a helper of the program's */
    const char *file = file_part(name), *end = strrchr(file, '.');
    bool in_libs = !strncasecmp(name, "LIBS:", 5), plain = file == name || (in_libs && file == name + 5);
    char full[PATH_MAX], place[2 * PATH_MAX + 64] = "";
    struct missing new = { .kind = MISS_REST, .due = vclock_now_us() + TELL_US }, *m;
    int i;

    if (end && end != file && !strcasecmp(end, ".library") && !vfs_own_library(file, full, sizeof(full)))
    {
        /* where OpenLibrary() looks: LIBS:, and the name as it is */
        snprintf(full, sizeof(full), "LIBS:%s", in_libs ? name + 5 : name);
        if (((in_libs || !strchr(name, ':')) && is_no_good(full, place, sizeof(place))) ||
            (!in_libs && full_name(task, name, full, sizeof(full)) && is_no_good(full, place, sizeof(place))))
            new.kind = MISS_BAD;
        else
            *place = 0;
        if (new.kind == MISS_REST && !in_liblist(file))     /* else the ROM's or the program's own, too old */
        {
            new.kind = plain ? MISS_LIBS : MISS_PATH;
            if (plain)
                two_places(is_shell(s_main_task) || (who != g_loadfile && (task == s_main_task || is_shell(task))), place,
                           sizeof(place));
            else if (in_libs || full_name(task, name, full, sizeof(full)))
                place_of(full, place, sizeof(place));
        }
        for (size_t k = 0; new.kind != MISS_REST && k < sizeof(s_known) / sizeof(s_known[0]); k++)
            if (!strcasecmp(file, s_known[k].name))
                new.aminet = s_known[k].aminet;
    }
    if (new.kind == MISS_LIBS)
        name = file;

    for (i = 0; i < s_num_missing && strcasecmp(file_part(s_missing[i].name), file); i++)
        ;
    m = &s_missing[i];
    if (i < s_num_missing ? m->told || m->kind >= new.kind : i == sizeof(s_missing) / sizeof(s_missing[0]))
        return;
    new.name = strdup(name);
    new.who = printable(who, false);
    new.place = printable(place, false);
    if (!new.name || !new.who || !new.place)
    {
        free(new.name);
        free(new.who);
        free(new.place);
        return;
    }
    if (i < s_num_missing)
    {
        new.due = m->due;
        free(m->name);
        free(m->who);
        free(m->place);
    }
    else
        s_num_missing++;
    *m = new;
}

/* It has opened now, from wherever. */
static void drop_missing(const char *name)
{
    for (int i = 0; i < s_num_missing; i++)
        if (!s_missing[i].told && !strcasecmp(file_part(s_missing[i].name), file_part(name)))
        {
            free(s_missing[i].name);
            free(s_missing[i].who);
            free(s_missing[i].place);
            memmove(&s_missing[i], &s_missing[i + 1], (--s_num_missing - i) * sizeof(s_missing[0]));
            return;
        }
}

static void tell_known(bool all)
{
    for (int i = 0; i < s_num_missing; i++)
    {
        struct missing *m = &s_missing[i];

        if (!m->aminet || m->told || (!all && vclock_now_us() < m->due))
            continue;
        m->told = true;
        if (m->kind == MISS_BAD)
            lxa_error("%s is too old for %s, or damaged", m->place, m->who);
        else
            lxa_error("%s is not there. If %s needs it, put it into %s; it is on https://aminet.net/package/%s",
                      file_part(m->name), m->who, *m->place ? m->place : "LIBS:", m->aminet);
    }
}

/* One line with all of the libraries, or all of the rest, that are not told yet:
 * those that go into one place together. */
static void tell_missing(bool libraries)
{
    const char *who = NULL;
    char *text = NULL;
    size_t size;
    FILE *f = open_memstream(&text, &size);

    for (int i = 0; f && i < s_num_missing; i++)
    {
        struct missing *m = &s_missing[i];
        int count = 0;

        if (m->told || (m->kind != MISS_REST) != libraries)
            continue;
        for (int k = i; k < s_num_missing; k++)
        {
            struct missing *other = &s_missing[k];
            char *name;

            if (other->told || (other->kind != MISS_REST) != libraries)
                continue;
            if (k != i && (m->kind == MISS_BAD || other->kind == MISS_BAD || strcmp(m->place, other->place)))
                continue;
            name = printable(other->name, true);
            fprintf(f, "%s%s", who ? ", " : "", name ? name : "?");
            free(name);
            who = !who || !strcmp(who, other->who) ? other->who : g_loadfile;
            other->told = true;
            count++;
        }
        if (m->kind == MISS_BAD)
            fprintf(f, " (%s is too old for it, or damaged)", m->place);
        else if (*m->place)
            fprintf(f, " (%s into %s)", count > 1 ? "they go" : "it goes", m->place);
    }
    if (f && fclose(f) == 0 && who)
        lxa_error("%s could not open %s", who, text);
    free(text);
}

void lxa_cli_frame(void)
{
    tell_known(false);
}

void lxa_cli_library(const char *name, bool opened)
{
    static char told[256];
    char amiga[80], path[PATH_MAX], found[PATH_MAX];

    if (g_library_mode || !name || strlen(name) >= 256)     /* no name: a wild pointer */
        return;
    if (opened)
    {
        drop_missing(name);
        return;
    }

    /* A system directory of the user's own, or one lxa does not update, may lack
     * a library that lxa once had in its ROM.  Few programs say what that means:
     * without diskfont.library all fonts look like topaz.  IPrefs asks for that
     * one before the program starts, if the preferences name a font. */
    if ((g_program_loaded || !strcmp(name, "diskfont.library")) && strlen(name) < 64 &&
        vfs_own_library(name, path, sizeof(path)))
    {
        const char *drawer = vfs_is_device_name(name) ? "DEVS" : "LIBS";

        snprintf(amiga, sizeof(amiga), "%s:%s", drawer, name);
        if (first_time(told, sizeof(told), name) && (!vfs_resolve_path(amiga, found, sizeof(found)) || !is_file(found)))
        {
            if (!rtg_enabled() && (!strcmp(name, "Picasso96API.library") || !strcmp(name, "cybergraphics.library")))
                lxa_error("%s needs a graphics board: use --rtg", name);
            else
                lxa_error("%s: has no %s; the one that comes with lxa is in %s", drawer, name, path);
        }
    }
    if (g_program_loaded)
        hold_missing(name);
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
    bool failed = program_rc < 0 || program_rc >= RETURN_FAIL;

    tell_known(true);
    if (s_end)
        return 128 + s_end;
    if (s_no_directory)
        return LXA_EXIT_FAILED;
    if (s_crashed)
    {
        tell_missing(true);     /* a likely cause */
        return LXA_EXIT_CRASHED;
    }
    if (g_program_exited && !g_program_loaded)
    {
        lxa_error("%s: not an Amiga program", g_loadfile);
        return LXA_EXIT_NO_PROGRAM;
    }
    if (failed || program_rc >= RETURN_ERROR)
        tell_missing(true);
    if (failed)
        tell_missing(false);
    /* 3.1's Type and others return 0 all the same: there a requester tells */
    if (s_output_lost && program_rc == 0)
        return LXA_EXIT_FAILED;
    /* only the low byte would arrive: 256 must not look like success */
    return program_rc < 0 || program_rc > 255 ? 255 : program_rc;
}
