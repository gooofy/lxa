/*
 * Probe: trackdisk.device's table of its units, 36 bytes behind the start of
 * its base.  Programs look there whether a drive is at work: ProTracker 4.1
 * waits until unit_flags of all of them is 0 before it opens its disk page.
 */
#include <exec/types.h>
#include <exec/devices.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <devices/trackdisk.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    struct Unit **units;
    int i;

    P_LONG("OpenDevice unit 0", OpenDevice((STRPTR)"trackdisk.device", 0, (struct IORequest *)io, 0));
    units = (struct Unit **)((UBYTE *)io->io_Device + 36);
    P_BOOL("entry 0 is io_Unit", units[0] == io->io_Unit);
    for (i = 0; i < 4; i++) {
        P_LONG("unit", i);
        P_NULL("  entry", units[i]);
        if (units[i]) {
            P_LONG("  unit_flags", units[i]->unit_flags);
            P_LONG("  unit_MsgPort.mp_Node.ln_Type", units[i]->unit_MsgPort.mp_Node.ln_Type);
        }
    }
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return 0;
}
