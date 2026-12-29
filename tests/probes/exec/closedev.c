/*
 * Probe (Task S19): what CloseDevice() leaves in io_Device and io_Unit.
 * exec itself changes neither (probe exec/devlife), so it is what each device
 * does.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/io.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static void left(const char *label, APTR p, APTR before)
{
    P_STR(label, !p ? "NULL" : p == (APTR)-1 ? "-1" : p == before ? "as it was" : "other");
}

int main(void)
{
    static const struct { const char *name; LONG unit; } devs[] = {
        { "audio.device", 0 }, { "console.device", -1 }, { "gameport.device", 1 }, { "input.device", 0 },
        { "keyboard.device", 0 }, { "timer.device", 0 }, { "timer.device", 1 }, { "trackdisk.device", 0 },
        { "clipboard.device", 0 }, { "parallel.device", 0 }, { "printer.device", 0 },
    };
    struct MsgPort *port = CreateMsgPort();
    int i;

    for (i = 0; i < (int)(sizeof(devs) / sizeof(devs[0])); i++) {
        struct IORequest *io = CreateIORequest(port, 256);
        APTR dev, unit;

        P_SECTION(devs[i].name);
        if (OpenDevice((STRPTR)devs[i].name, devs[i].unit, io, 0))
            continue;
        dev = io->io_Device;
        unit = io->io_Unit;
        CloseDevice(io);
        left("io_Device", io->io_Device, dev);
        left("io_Unit", io->io_Unit, unit);
        DeleteIORequest(io);
    }
    DeleteMsgPort(port);
    return 0;
}
