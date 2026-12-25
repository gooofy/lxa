/*
 * Loading disk libraries: what lxa does better than AmigaOS 3.1 (Phase
 * 281), so there is nothing to compare with.  The rest is in the probes
 * exec/libtask, libwait, libprio, libremove, libvolreq and liblife.
 * - Between the init routine (in ramlib) and the Open vector (in the
 *   opener) a library is not expunged; 3.1 expunges it when an allocation
 *   fails then, and OpenLibrary() returns NULL.
 * - It is no longer protected when the opener was removed meanwhile.
 * - An init routine that opens its own library gets NULL; 3.1 hangs.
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
#include "../../probes/exec/liblife/log.h"
#include "../../probes/exec/liblife/lxaprobe_library.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define OWN "T:lxaprobe.library"

static struct Log g_log;
static LONG g_fails;
static BOOL g_self;
static volatile LONG g_inits, g_done, g_stop, g_nested;
static struct Library *volatile g_lib;

static void check(BOOL ok, const char *what)
{
    PutStr((STRPTR)(ok ? "PASS: " : "FAIL: "));
    PutStr((STRPTR)what);
    PutStr((STRPTR)"\n");
    if (!ok)
        g_fails++;
}

static BOOL reached(volatile LONG *v)
{
    int i;

    for (i = 0; i < 150 && !*v; i++)
        Delay(1);
    return *v != 0;
}

static void hook(struct Log *log, char what)
{
    if (what != 'I')
        return;
    g_inits++;
    if (g_self) {
        if (g_inits < 3)
            g_nested = OpenLibrary((STRPTR)OWN, 0) ? 1 : 2;
    } else
        Delay(20);
}

static void opener(void)
{
    struct Library *l = OpenLibrary((STRPTR)OWN, 0);

    Forbid();
    g_lib = l;
    g_done = 1;
}

static void hog(void)
{
    volatile LONG n = 0;

    while (!g_stop)
        n++;
}

static struct Library *in_memory(void)
{
    struct Library *l;

    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, (STRPTR)"lxaprobe.library");
    Permit();
    return l;
}

static void failing_alloc(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

/* the library is loaded, its opener (priority -5) has not run since */
static struct Process *caught(void)
{
    struct Process *p;

    g_inits = g_done = g_stop = 0;
    g_lib = NULL;
    p = CreateNewProcTags(NP_Entry, (ULONG)opener, NP_Priority, -5, TAG_DONE);
    reached(&g_inits);
    CreateNewProcTags(NP_Entry, (ULONG)hog, NP_Priority, -1, TAG_DONE);
    Delay(40);
    check(!g_done && in_memory(), "loaded, not yet opened");
    return p;
}

int main(void)
{
    BPTR fh = Open((STRPTR)OWN, MODE_NEWFILE);
    struct Process *p;
    struct Library *l;

    if (!fh)
        return 20;
    Write(fh, (APTR)lxaprobe_library, sizeof(lxaprobe_library));
    Close(fh);
    g_log.port.mp_Node.ln_Name = (char *)LOG_NAME;
    g_log.port.mp_Flags = PA_IGNORE;
    g_log.hook = hook;
    AddPort(&g_log.port);

    caught();
    failing_alloc();
    check(in_memory() != NULL, "a failing allocation does not expunge it");
    l = in_memory();
    if (l)
        RemLibrary(l);
    check(in_memory() != NULL, "RemLibrary does not expunge it");
    g_stop = 1;
    check(reached(&g_done) && g_lib, "it is opened");
    check(g_inits == 1, "one Init");
    if (g_lib)
        CloseLibrary(g_lib);
    failing_alloc();
    check(!in_memory(), "expunged once closed");

    p = caught();
    RemTask(&p->pr_Task);
    failing_alloc();
    check(!in_memory(), "expunged when the opener was removed");
    g_stop = 1;
    Delay(5);

    g_self = TRUE;
    g_inits = g_done = 0;
    g_lib = NULL;
    CreateNewProcTags(NP_Entry, (ULONG)opener, NP_Priority, 0, TAG_DONE);
    check(reached(&g_done) && g_lib, "Init opens its own library: the opener gets it");
    check(g_nested == 2 && g_inits == 1, "Init gets NULL");
    if (g_lib)
        CloseLibrary(g_lib);
    failing_alloc();
    check(!in_memory(), "expunged");

    RemPort(&g_log.port);
    DeleteFile((STRPTR)OWN);
    return g_fails ? 20 : 0;
}
