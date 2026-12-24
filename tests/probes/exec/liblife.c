/*
 * Probe (Phase 281): which vectors of a disk library OpenLibrary() calls,
 * and whether they run under Forbid().  The library (liblife/) notes the
 * calls; the probe writes it to T:.
 * - the name asked for decides: a library loaded under another spelling is
 *   not opened (NULL) and does not stay;
 * - an init routine that fails: NULL, nothing stays allocated;
 * - too old, or an Open vector that fails: what happens to the library;
 * - two tasks open it at once and the init routine waits: one Init.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"
#include "subtask.h"
#include "liblife/log.h"
#include "liblife/lxaprobe_library.h"

#define LIBNAME "lxaprobe.library"

static struct Log g_log;
static struct Task *g_main;
static struct Library *volatile g_lib;

static void failing_alloc(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

static int nodes(void)
{
    struct Node *n;
    int c = 0;

    Forbid();
    for (n = SysBase->LibList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        const char *a = n->ln_Name, *b = LIBNAME;
        while (*a && *a == *b)
            a++, b++;
        if (*a == *b)
            c++;
    }
    Permit();
    return c;
}

/* I)nit O)pen C)lose E)xpunge; "f" under Forbid() */
static void show(const char *what)
{
    int i;

    probe_s(what);
    probe_s(":");
    for (i = 0; i < g_log.n; i++) {
        probe_ch(' ');
        probe_ch(g_log.ev[i].what);
        if (g_log.ev[i].forbidden)
            probe_ch('f');
    }
    probe_s(", in LibList ");
    probe_dec(nodes());
    probe_ch('\n');
    g_log.n = 0;
}

static struct Library *try(const char *name, LONG version)
{
    struct Library *l = OpenLibrary((STRPTR)name, version);

    probe_s(name);
    P_NULL("", l);
    show("  calls");
    return l;
}

static void close(struct Library *l)
{
    if (l)
        CloseLibrary(l);
    show("  close");
    failing_alloc();
    show("  failed allocation");
}

static void opener(void)
{
    g_lib = OpenLibrary((STRPTR)"T:" LIBNAME, 0);
    Forbid();                       /* until the task is gone */
    Signal(g_main, SIGBREAKF_CTRL_F);
}

int main(void)
{
    BPTR fh, dir, old;
    ULONG before;
    int i;

    fh = Open((STRPTR)"T:" LIBNAME, MODE_NEWFILE);
    if (!fh)
        return 20;
    Write(fh, (APTR)lxaprobe_library, sizeof(lxaprobe_library));
    Close(fh);
    g_main = g_log.opener = FindTask(NULL);
    g_log.port.mp_Node.ln_Name = (char *)LOG_NAME;
    g_log.port.mp_Flags = PA_IGNORE;
    AddPort(&g_log.port);

    P_SECTION("names");
    close(try("T:lxaprobe.library", 0));
    close(try("T:LXAprobe.library", 0));
    close(try("T:lxaprobe", 0));
    close(try("lxaprobe.library", 0));
    dir = Lock((STRPTR)"T:", SHARED_LOCK);
    old = CurrentDir(dir);
    close(try("lxaprobe.library", 0));
    close(try("Lxaprobe.library", 0));
    close(try("lxaprobe", 0));
    CurrentDir(old);
    UnLock(dir);

    P_SECTION("in memory");
    {
        struct Library *l = try("T:lxaprobe.library", 0);
        struct Library *l2 = try("T:LXAprobe.library", 0);

        if (l2)
            CloseLibrary(l2);
        l2 = try("lxaprobe.library", 0);
        P_BOOL("same base", l == l2);
        if (l2)
            CloseLibrary(l2);
        close(l);
    }

    P_SECTION("too old");
    close(try("T:lxaprobe.library", 4));

    P_SECTION("Open fails");
    g_log.mode = LOG_OPEN_FAILS;
    close(try("T:lxaprobe.library", 0));

    P_SECTION("Init fails");
    g_log.mode = LOG_INIT_FAILS;
    close(try("T:lxaprobe.library", 0));
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 20; i++)
        CloseLibrary(OpenLibrary((STRPTR)"T:" LIBNAME, 0));
    P_LONG("bytes lost in 20 opens", (LONG)(before - AvailMem(MEMF_ANY)));
    g_log.n = 0;

    P_SECTION("wrong name, memory");
    g_log.mode = LOG_PLAIN;
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 20; i++)
        CloseLibrary(OpenLibrary((STRPTR)"T:LXAprobe.library", 0));
    P_LONG("bytes lost in 20 opens", (LONG)(before - AvailMem(MEMF_ANY)));
    g_log.n = 0;

    P_SECTION("two openers, Init waits");
    {
        struct Library *l;
        struct Task *t;

        g_log.mode = LOG_INIT_WAITS;
        SetSignal(0, SIGBREAKF_CTRL_F);
        t = start_task("opener", opener, -1);   /* runs once this one waits */
        l = OpenLibrary((STRPTR)"T:" LIBNAME, 0);
        Wait(SIGBREAKF_CTRL_F);
        free_task(t);
        P_BOOL("both opened, same base", l && l == g_lib);
        show("calls");
        if (g_lib)
            CloseLibrary(g_lib);
        close(l);
    }

    RemPort(&g_log.port);
    DeleteFile((STRPTR)"T:" LIBNAME);
    return 0;
}
