/*
 * Probe (Task S1): what the handlers of DF0: and DF1: answer to
 * ACTION_DISK_INFO without a disk in the drive.  The sizes are those of a
 * double density disk all the same (SysInfo's page DRIVES shows them).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

int main(void)
{
    static const char *const drives[] = { "DF0:", "DF1:" };
    struct InfoData *id = AllocMem(sizeof(*id), MEMF_PUBLIC | MEMF_CLEAR);
    int i;

    for (i = 0; i < 2; i++) {
        struct MsgPort *port = DeviceProc((STRPTR)drives[i]);

        P_SECTION(drives[i]);
        P_NULL("DeviceProc()", port);
        if (!port)
            continue;
        P_LONG("ACTION_DISK_INFO", DoPkt(port, ACTION_DISK_INFO, MKBADDR(id), 0, 0, 0, 0));
        P_LONG("id_NumSoftErrors", id->id_NumSoftErrors);
        P_LONG("id_UnitNumber", id->id_UnitNumber);
        P_LONG("id_DiskState", id->id_DiskState);
        P_LONG("id_NumBlocks", id->id_NumBlocks);
        P_LONG("id_NumBlocksUsed", id->id_NumBlocksUsed);
        P_LONG("id_BytesPerBlock", id->id_BytesPerBlock);
        P_HEX("id_DiskType", id->id_DiskType);
        P_NULL("id_VolumeNode", (APTR)id->id_VolumeNode);
        P_LONG("id_InUse", id->id_InUse);
    }
    FreeMem(id, sizeof(*id));
    return 0;
}
