/*
 * Loading disk libraries and devices: what lxa does better than AmigaOS 3.1 (Phase
 * 281), so there is nothing to compare with.  The rest is in the probes
 * exec/libtask, libwait, libprio, libremove, libvolreq and liblife.
 * - Between the init routine (in ramlib) and the Open vector (in the
 *   opener) a library is not expunged; 3.1 expunges it when an allocation
 *   fails then, and OpenLibrary() returns NULL.
 * - It is no longer protected when the opener was removed meanwhile.
 * - An init routine that opens its own library gets NULL; 3.1 hangs.
 * - A library that is asked for as a device keeps its code; 3.1 unloads that,
 *   and expunging the library crashes (probe exec/devlife).
 * - lxa's own devices survive a failing allocation in their Open vector, which
 *   expunges what nobody has open.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/errors.h>
#include <exec/io.h>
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

static void failing_alloc(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

/* all memory taken: nothing is expunged for it, and Open fails.  unit: one that
 * was not open before (clipboard.device keeps a unit in memory).  lxa's
 * supervisor stack is at the top of the fast memory and not allocated (roadmap,
 * Phase 283): nobody may write there. */
#define SUPER_STACK ((APTR)0x07ffc000)
#define SUPER_STACK_SIZE 0x4000

static void open_without_memory(const char *name, ULONG unit)
{
    static struct MinNode *blocks;
    struct MsgPort *port = CreateMsgPort();
    struct IORequest *io = CreateIORequest(port, 256);
    struct MinNode *b;
    APTR stack;
    ULONG size;
    LONG err, again;
    BOOL kept;

    PutStr((STRPTR)name);
    PutStr((STRPTR)"\n");
    failing_alloc();                    /* the others would make room */
    err = OpenDevice((STRPTR)name, 0, io, 0);
    if (!err)
        CloseDevice(io);
    check(!err, "it opens");

    Forbid();
    stack = AllocAbs(SUPER_STACK_SIZE, SUPER_STACK);
    for (size = 0x1000000; size >= 8; size >>= 1)
        while ((b = AllocMem(size, MEMF_ANY | MEMF_NO_EXPUNGE)) != NULL) {
            b->mln_Succ = blocks;
            b->mln_Pred = (struct MinNode *)size;
            blocks = b;
        }
    kept = FindName(&SysBase->DeviceList, (STRPTR)name) != NULL;
    err = OpenDevice((STRPTR)name, unit, io, 0);
    if (!err)
        CloseDevice(io);
    while ((b = blocks) != NULL) {
        blocks = b->mln_Succ;
        FreeMem(b, (ULONG)b->mln_Pred);
    }
    if (stack)
        FreeMem(stack, SUPER_STACK_SIZE);
    again = OpenDevice((STRPTR)name, unit, io, 0);
    if (!again)
        CloseDevice(io);
    Permit();
    check(kept && err, "without memory it does not");
    check(!again, "then it does again");
    DeleteIORequest(io);
    DeleteMsgPort(port);
}

static struct Library *in_memory(void)
{
    struct Library *l;

    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, (STRPTR)"lxaprobe.library");
    Permit();
    return l;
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

    {
        struct MsgPort *port = CreateMsgPort();
        struct IORequest *io = CreateIORequest(port, 256);

        g_self = FALSE;
        check(OpenDevice((STRPTR)OWN, 0, io, 0) == IOERR_OPENFAIL && in_memory(), "a library is no device");
        failing_alloc();
        check(!in_memory(), "expunged");
        DeleteIORequest(io);
        DeleteMsgPort(port);
    }
    open_without_memory("serial.device", 0);
    open_without_memory("parallel.device", 0);
    open_without_memory("printer.device", 0);
    open_without_memory("clipboard.device", 1);
    open_without_memory("narrator.device", 0);

    RemPort(&g_log.port);
    DeleteFile((STRPTR)OWN);
    return g_fails ? 20 : 0;
}
