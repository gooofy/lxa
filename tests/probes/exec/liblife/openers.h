/*
 * Several processes that open disk libraries, for the probes exec/libwait,
 * libprio and libremove: one opens lxaprobe.library, whose vectors do what
 * g_mode says, the others 3.1's own.  Every wait is bounded: a hang shows
 * as FALSE.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"
#include "log.h"
#include "lxaprobe_library.h"

extern struct ExecBase *SysBase;

#define OWN "T:lxaprobe.library"

enum { NOTHING, OPEN_WAITS_FOR_CHILD, INIT_OPENS_ANOTHER, INIT_DELAYS };

static struct Log g_log;
static LONG g_mode;
static volatile LONG g_inits, g_ended, g_child, g_nested;
static volatile LONG g_done[3];
static struct Library *volatile g_lib[3];

static BOOL reached(volatile LONG *v)
{
    int i;

    for (i = 0; i < 150 && !*v; i++)        /* 3 s */
        Delay(1);
    return *v != 0;
}

static struct Process *start(const char *name, void (*fn)(void), LONG pri)
{
    return CreateNewProcTags(NP_Entry, (ULONG)fn, NP_Name, (ULONG)name, NP_Priority, pri, TAG_DONE);
}

static void child(void)
{
    struct Library *l = OpenLibrary((STRPTR)"iffparse.library", 0);
    LONG r = l ? 1 : 2;

    if (l)
        CloseLibrary(l);
    Forbid();
    g_child = r;
}

static void hook(struct Log *log, char what)
{
    if (what == 'I') {
        g_inits++;
        if (g_mode == INIT_OPENS_ANOTHER) {
            struct Library *l = OpenLibrary((STRPTR)"iffparse.library", 0);

            g_nested = l ? 1 : 2;
            if (l)
                CloseLibrary(l);
        }
        if (g_mode == INIT_DELAYS)
            Delay(40);
        g_ended++;
    }
    if (what == 'O' && g_mode == OPEN_WAITS_FOR_CHILD) {
        start("child", child, 0);
        reached(&g_child);
    }
}

static void open_one(int n, const char *name)
{
    struct Library *l = OpenLibrary((STRPTR)name, 0);

    Forbid();                       /* until the process is gone */
    g_lib[n] = l;
    g_done[n] = 1;
}

static void opener0(void) { open_one(0, OWN); }
static void opener1(void) { open_one(1, "iffparse.library"); }
static void opener2(void) { open_one(2, "asl.library"); }

static BOOL setup(void)
{
    BPTR fh = Open((STRPTR)OWN, MODE_NEWFILE);

    if (!fh)
        return FALSE;
    Write(fh, (APTR)lxaprobe_library, sizeof(lxaprobe_library));
    Close(fh);
    g_log.port.mp_Node.ln_Name = (char *)LOG_NAME;
    g_log.port.mp_Flags = PA_IGNORE;
    g_log.hook = hook;
    AddPort(&g_log.port);
    return TRUE;
}

/* close what was opened, expunge it, and forget the counts */
static void begin(const char *title, LONG mode)
{
    APTR p;
    int i;

    for (i = 0; i < 3; i++) {
        if (g_lib[i])
            CloseLibrary(g_lib[i]);
        g_lib[i] = NULL;
        g_done[i] = 0;
    }
    p = AllocMem(0x7ffffff0, MEMF_ANY);
    if (p)
        FreeMem(p, 0x7ffffff0);
    g_inits = g_ended = g_child = g_nested = g_log.n = 0;
    g_mode = mode;
    P_SECTION(title);
}

static void cleanup(void)
{
    begin("end", NOTHING);
    RemPort(&g_log.port);
    DeleteFile((STRPTR)OWN);
}
