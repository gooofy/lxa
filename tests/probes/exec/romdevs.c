/*
 * Probe (Task S19): the devices in 3.1's ROM when an allocation fails, and
 * RemDevice() of them, closed or open: they stay and can be opened.  (Whether the
 * system has them open differs, so that is not shown.)  Not here: scsi.device,
 * which the reference has only with a drive.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static const struct { const char *name; LONG unit; } devs[] = {
    { "console.device", -1 }, { "gameport.device", 1 }, { "input.device", 0 },
    { "keyboard.device", 0 }, { "ramdrive.device", 0 }, { "timer.device", 0 }, { "trackdisk.device", 0 },
};
#define N ((int)(sizeof(devs) / sizeof(devs[0])))

static struct Library *find(const char *name)
{
    struct Library *l;

    Forbid();
    l = (struct Library *)FindName(&SysBase->DeviceList, (STRPTR)name);
    Permit();
    return l;
}

static void show(const char *what)
{
    int i;

    P_SECTION(what);
    for (i = 0; i < N; i++) {
        struct Library *l = find(devs[i].name);

        probe_s(devs[i].name);
        probe_s(l ? ": in memory\n" : ": not in memory\n");
    }
}

static void open_all(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    P_SECTION("OpenDevice");
    for (i = 0; i < N; i++) {
        struct IORequest *io = CreateIORequest(port, 256);
        LONG err = OpenDevice((STRPTR)devs[i].name, devs[i].unit, io, 0);

        P_LONG(devs[i].name, err);
        if (!err)
            CloseDevice(io);
        DeleteIORequest(io);
    }
    DeleteMsgPort(port);
}

static const char *delexp(struct Library *l)
{
    return l && (l->lib_Flags & LIBF_DELEXP) ? "yes\n" : "no\n";
}

/* what RemDevice() does to a device that this program has open */
static void remove_open(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    P_SECTION("RemDevice() when open, LIBF_DELEXP");
    for (i = 0; i < N; i++) {
        struct IORequest *io = CreateIORequest(port, 256);
        struct Library *l;

        if (OpenDevice((STRPTR)devs[i].name, devs[i].unit, io, 0) == 0) {
            l = (struct Library *)io->io_Device;
            probe_s(devs[i].name);
            probe_s(": before ");
            probe_s(delexp(l));
            RemDevice(io->io_Device);
            probe_s(devs[i].name);
            probe_s(": after it ");
            probe_s(delexp(l));
            CloseDevice(io);
            probe_s(devs[i].name);
            probe_s(find(devs[i].name) == l ? ": closed, in memory, " : ": closed, gone, ");
            probe_s(delexp(find(devs[i].name)));
        }
        DeleteIORequest(io);
    }
    DeleteMsgPort(port);
}

int main(void)
{
    APTR p;
    int i;

    show("at first");
    p = AllocMem(0x7ffffff0, MEMF_ANY);
    if (p)
        FreeMem(p, 0x7ffffff0);
    show("after a failed allocation");
    open_all();
    p = AllocMem(0x7ffffff0, MEMF_ANY);
    if (p)
        FreeMem(p, 0x7ffffff0);
    show("opened, closed, and a failed allocation");
    for (i = 0; i < N; i++) {
        struct Library *l = find(devs[i].name);

        if (l)
            RemDevice((struct Device *)l);
    }
    show("after RemDevice()");
    open_all();
    show("at last");
    remove_open();
    open_all();
    return 0;
}
