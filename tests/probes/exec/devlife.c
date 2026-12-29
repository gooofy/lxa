/*
 * Probe (Task S19): devices that are not in memory.  AmigaOS 3.1 loads them
 * as it loads libraries (probe exec/liblife): the device (liblife/) notes the
 * calls of its vectors, the probe writes it to T:, which is added to DEVS:.
 * - where the file is looked for: DEVS:, then the plain name; the spelling
 *   counts, and a device in memory is found by the file part of a path;
 * - what OpenDevice() returns and leaves in the request: no such file, a file
 *   that is no program or a library, Init fails, Open fails;
 * - no version is asked for, so none is too old;
 * - after the last Close the device stays, until RemDevice() or an allocation
 *   that fails expunges it; with LIBF_DELEXP the last Close does;
 * - two tasks open it at once and Init waits: one Init.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/errors.h>
#include <exec/io.h>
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
#include "liblife/lxaprobe_device.h"

#define DEVNAME "lxaprobe.device"
#define LIBNAME "lxaprobe.library"

static struct Log g_log;
static struct Task *g_main;
static struct IOStdReq g_io, g_io2;
static volatile LONG g_err2;
/* the request when the Open vector is called */
static struct { BOOL own; APTR unit; BYTE error; UBYTE type; } g_seen;
static BOOL g_lib_first;            /* at the last Expunge the library was gone */

static struct Node *in_list(struct List *list, const char *name)
{
    struct Node *n;

    Forbid();
    n = FindName(list, (STRPTR)name);
    Permit();
    return n;
}

static void hook(struct Log *log, char what)
{
    if (what == 'O' && log->io) {
        g_seen.own = log->io->io_Device == (struct Device *)FindName(&SysBase->DeviceList, (STRPTR)DEVNAME);
        g_seen.unit = log->io->io_Unit;
        g_seen.error = log->io->io_Error;
        g_seen.type = log->io->io_Message.mn_Node.ln_Type;
    }
    if (what == 'E')
        g_lib_first = FindName(&SysBase->LibList, (STRPTR)LIBNAME) == NULL;
}

static void failing_alloc(ULONG flags)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY | flags);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

/* I)nit O)pen C)lose E)xpunge; "f" under Forbid() */
static void show(const char *what)
{
    struct Library *l = (struct Library *)in_list(&SysBase->DeviceList, DEVNAME);
    int i;

    probe_s(what);
    probe_s(":");
    for (i = 0; i < g_log.n; i++) {
        probe_ch(' ');
        probe_ch(g_log.ev[i].what);
        if (g_log.ev[i].forbidden)
            probe_ch('f');
    }
    if (l) {
        probe_s(", in DeviceList, open ");
        probe_dec(l->lib_OpenCnt);
        if (l->lib_Flags & LIBF_DELEXP)
            probe_s(", LIBF_DELEXP");
        probe_ch('\n');
    } else
        probe_s(", not in DeviceList\n");
    g_log.n = 0;
}

static void pointer(const char *label, APTR p, APTR before, APTR base)
{
    probe_s(label);
    probe_s(!p ? "NULL" : p == before ? "as before" : p == (APTR)-1 ? "-1" : base && p == base ? "the device" : "other");
}

static void request(struct IOStdReq *io)
{
    APTR base = in_list(&SysBase->DeviceList, DEVNAME);

    pointer(", io_Device ", io->io_Device, (APTR)0x1234, base);
    pointer(", io_Unit ", io->io_Unit, (APTR)0x5678, base);
}

static LONG try(const char *name)
{
    LONG err;

    g_io.io_Device = (struct Device *)0x1234;
    g_io.io_Unit = (struct Unit *)0x5678;
    g_io.io_Error = 99;
    g_io.io_Message.mn_Node.ln_Type = NT_MESSAGE;
    err = OpenDevice((STRPTR)name, 7, (struct IORequest *)&g_io, 0);
    probe_s(name);
    probe_s(" = ");
    probe_dec(err);
    probe_s(", io_Error ");
    probe_dec(g_io.io_Error);
    request(&g_io);
    probe_s(", ln_Type ");
    probe_dec(g_io.io_Message.mn_Node.ln_Type);
    probe_ch('\n');
    show("  calls");
    return err;
}

static void close(void)
{
    CloseDevice((struct IORequest *)&g_io);
    probe_s("  closed");
    request(&g_io);
    probe_ch('\n');
    show("  calls");
}

static void open_close(const char *name)
{
    if (!try(name))
        close();
    failing_alloc(0);
    show("  failed allocation");
}

static BOOL write_file(const char *name, const void *data, LONG len)
{
    BPTR fh = Open((STRPTR)name, MODE_NEWFILE);

    if (!fh)
        return FALSE;
    Write(fh, (APTR)data, len);
    Close(fh);
    return TRUE;
}

static void opener(void)
{
    LONG err = OpenDevice((STRPTR)"T:" DEVNAME, 0, (struct IORequest *)&g_io2, 0);

    Forbid();                       /* until the task is gone */
    g_err2 = err;
    Signal(g_main, SIGBREAKF_CTRL_F);
}

static void lost(const char *name)
{
    ULONG before = AvailMem(MEMF_ANY);
    int i;

    for (i = 0; i < 20; i++)
        if (!OpenDevice((STRPTR)name, 0, (struct IORequest *)&g_io, 0))
            CloseDevice((struct IORequest *)&g_io);
    failing_alloc(0);
    P_LONG("bytes lost in 20 opens", (LONG)(before - AvailMem(MEMF_ANY)));
    g_log.n = 0;
}

/* the version in the RomTag of a copy of the device */
static BOOL write_version(UBYTE version)
{
    static UBYTE copy[sizeof(lxaprobe_device)];
    int i;

    for (i = 0; i < (int)sizeof(copy); i++)
        copy[i] = lxaprobe_device[i];
    for (i = 0; i + 1 < (int)sizeof(copy); i += 2)
        if (copy[i] == 0x4a && copy[i + 1] == 0xfc)
            break;
    copy[i + 11] = version;
    return write_file("T:" DEVNAME, copy, sizeof(copy));
}

/* A library opened as a device, and the other way round.  On 3.1 it stays in
 * its list although its code is unloaded, so that the next failing allocation
 * crashes: take it out. */
static void wrong_kind(struct List *list, const char *name, struct List *other)
{
    struct Node *n;

    g_io.io_Device = NULL;
    if (other == &SysBase->DeviceList) {
        LONG err = OpenDevice((STRPTR)"T:" LIBNAME, 0, (struct IORequest *)&g_io, 0);
        P_LONG("OpenDevice", err);
        P_LONG("io_Error", g_io.io_Error);
    } else {
        struct Library *l = OpenLibrary((STRPTR)"T:" DEVNAME, 0);

        P_NULL("OpenLibrary", l);
    }
    P_LONG("vectors called", g_log.n);
    P_BOOL("in the other list", in_list(other, name) != NULL);
    n = in_list(list, name);
    P_BOOL("in its own list", n != NULL);
    if (n) {
        Forbid();
        Remove(n);
        Permit();
    }
    g_log.n = 0;
}

int main(void)
{
    BPTR dir, old;
    ULONG before;

    if (!write_file("T:" DEVNAME, lxaprobe_device, sizeof(lxaprobe_device)))
        return 20;
    g_main = g_log.opener = FindTask(NULL);
    g_log.port.mp_Node.ln_Name = (char *)LOG_NAME;
    g_log.port.mp_Flags = PA_IGNORE;
    g_log.hook = hook;
    g_io.io_Message.mn_Length = g_io2.io_Message.mn_Length = sizeof(g_io);
    AddPort(&g_log.port);

    P_SECTION("names");
    open_close("T:lxaprobe.device");
    P_BOOL("io_Device was set when Open was called", g_seen.own);
    pointer("io_Unit was ", g_seen.unit, (APTR)0x5678, NULL);
    probe_ch('\n');
    P_LONG("io_Error was", g_seen.error);
    P_LONG("ln_Type was", g_seen.type);
    open_close("T:LXAprobe.device");
    open_close("T:lxaprobe");
    open_close("T:none/lxaprobe.device");
    open_close("lxaprobe.device");
    dir = Lock((STRPTR)"T:", SHARED_LOCK);
    old = CurrentDir(dir);
    open_close("lxaprobe.device");
    open_close("Lxaprobe.device");
    CurrentDir(old);
    UnLock(dir);

    P_SECTION("in DEVS:");
    AssignAdd((STRPTR)"DEVS", Lock((STRPTR)"T:", SHARED_LOCK));
    open_close("lxaprobe.device");
    open_close("DEVS:lxaprobe.device");
    open_close("LXAprobe.device");
    dir = Lock((STRPTR)"T:", SHARED_LOCK);
    RemAssignList((STRPTR)"DEVS", dir);
    UnLock(dir);

    P_SECTION("in memory");
    try("T:lxaprobe.device");
    g_io2 = g_io;
    try("lxaprobe.device");
    try("RAM:none/lxaprobe.device");
    try("T:LXAprobe.device");
    g_io = g_io2;
    close();
    g_io = g_io2;
    close();
    failing_alloc(MEMF_NO_EXPUNGE);
    show("  failed MEMF_NO_EXPUNGE allocation");
    g_io = g_io2;
    close();
    failing_alloc(0);
    show("  failed allocation");

    P_SECTION("no program");
    write_file("T:lxatext.device", "no program\n", 11);
    open_close("T:lxatext.device");
    P_SECTION("versions");
    write_version(0);
    open_close("T:lxaprobe.device");
    write_version(255);
    open_close("T:lxaprobe.device");
    write_version(3);

    P_SECTION("Open fails");
    g_log.mode = LOG_OPEN_FAILS;
    open_close("T:lxaprobe.device");

    P_SECTION("Init fails");
    g_log.mode = LOG_INIT_FAILS;
    open_close("T:lxaprobe.device");
    lost("T:lxaprobe.device");

    P_SECTION("memory");
    g_log.mode = LOG_PLAIN;
    lost("T:lxaprobe.device");
    P_SECTION("memory, wrong name");
    lost("T:LXAprobe.device");

    P_SECTION("RemDevice()");
    before = AvailMem(MEMF_ANY);
    try("T:lxaprobe.device");
    close();
    RemDevice((struct Device *)in_list(&SysBase->DeviceList, DEVNAME));
    show("closed, RemDevice");
    P_LONG("bytes lost", (LONG)(before - AvailMem(MEMF_ANY)));
    try("T:lxaprobe.device");
    RemDevice(g_io.io_Device);
    show("open, RemDevice");
    close();
    P_LONG("bytes lost", (LONG)(before - AvailMem(MEMF_ANY)));
    try("T:lxaprobe.device");
    RemDevice(g_io.io_Device);
    show("open, RemDevice");
    g_io2 = g_io;
    try("T:lxaprobe.device");
    close();
    g_io = g_io2;
    close();
    failing_alloc(0);
    show("failed allocation");

    P_SECTION("a library and a device, memory runs out");
    write_file("T:" LIBNAME, lxaprobe_library, sizeof(lxaprobe_library));
    P_LONG("OpenDevice", OpenDevice((STRPTR)"T:" DEVNAME, 0, (struct IORequest *)&g_io, 0));
    CloseDevice((struct IORequest *)&g_io);
    CloseLibrary(OpenLibrary((STRPTR)"T:" LIBNAME, 0));
    g_log.n = 0;
    failing_alloc(0);
    P_BOOL("the library goes first", g_lib_first);
    P_BOOL("library in memory", in_list(&SysBase->LibList, LIBNAME) != NULL);
    show("both");

    P_SECTION("two openers, Init waits");
    {
        struct Task *t;

        g_log.mode = LOG_INIT_WAITS;
        SetSignal(0, SIGBREAKF_CTRL_F);
        t = start_task("opener", opener, -1);   /* runs once this one waits */
        try("T:" DEVNAME);
        Wait(SIGBREAKF_CTRL_F);
        free_task(t);
        P_LONG("the other", g_err2);
        P_BOOL("same base", g_io.io_Device == g_io2.io_Device);
        show("calls");
        close();
        CloseDevice((struct IORequest *)&g_io2);
        failing_alloc(0);
        show("failed allocation");
    }

    P_SECTION("a library is no device");
    g_log.mode = LOG_PLAIN;
    wrong_kind(&SysBase->LibList, LIBNAME, &SysBase->DeviceList);
    P_SECTION("a device is no library");
    wrong_kind(&SysBase->DeviceList, DEVNAME, &SysBase->LibList);

    RemPort(&g_log.port);
    DeleteFile((STRPTR)"T:" DEVNAME);
    DeleteFile((STRPTR)"T:" LIBNAME);
    DeleteFile((STRPTR)"T:lxatext.device");
    return 0;
}
