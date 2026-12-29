/*
 * Probe (Task S19): the life of the devices that AmigaOS 3.1 loads from DEVS:
 * (exec/devlife has the rules of exec itself).  They go when an allocation
 * fails, or by RemDevice(), when nobody has them open.  RemDevice() of an open
 * one: clipboard.device notes LIBF_DELEXP but stays, printer.device goes with
 * the last Close, serial.device and parallel.device forget it.
 *
 * rdd: before the agent (which keeps serial.device open)
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/io.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static struct Library *find(const char *name)
{
    struct Library *l;

    Forbid();
    l = (struct Library *)FindName(&SysBase->DeviceList, (STRPTR)name);
    Permit();
    return l;
}

static void failing_alloc(ULONG flags)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY | flags);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

static void state(const char *what, const char *name)
{
    struct Library *l = find(name);

    probe_s(what);
    if (l) {
        probe_s(": in memory, open ");
        probe_dec(l->lib_OpenCnt);
        probe_s(l->lib_Flags & LIBF_DELEXP ? ", LIBF_DELEXP\n" : "\n");
    } else
        probe_s(": gone\n");
}

int main(void)
{
    static const char *const devs[] = { "clipboard.device", "serial.device", "parallel.device", "printer.device" };
    int i;

    for (i = 0; i < 4; i++) {
        const char *name = devs[i];
        struct MsgPort *port = CreateMsgPort();
        struct IORequest *io = CreateIORequest(port, 256);
        LONG err;

        P_SECTION(name);
        failing_alloc(0);
        err = OpenDevice((STRPTR)name, 0, io, 0);
        P_LONG("OpenDevice", err);
        if (err)
            continue;
        P_BOOL("io_Device is the one in DeviceList", io->io_Device == (struct Device *)find(name));
        state("open", name);
        CloseDevice(io);
        state("closed", name);
        failing_alloc(MEMF_NO_EXPUNGE);
        state("failed MEMF_NO_EXPUNGE allocation", name);
        failing_alloc(0);
        state("failed allocation", name);

        P_LONG("OpenDevice", OpenDevice((STRPTR)name, 0, io, 0));
        RemDevice(io->io_Device);
        state("RemDevice when open", name);
        CloseDevice(io);
        state("closed", name);
        if (find(name)) {
            RemDevice((struct Device *)find(name));
            state("RemDevice when closed", name);
        }

        P_LONG("OpenDevice", OpenDevice((STRPTR)name, 0, io, 0));
        CloseDevice(io);
        state("closed", name);
        if (find(name))
            RemDevice((struct Device *)find(name));
        state("RemDevice when closed", name);
        DeleteIORequest(io);
        DeleteMsgPort(port);
    }
    return 0;
}
