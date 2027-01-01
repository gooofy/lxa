/*
 * Probe (Task S1): version, revision and IdString of the devices in the ROM,
 * as exec/romversions has them for its libraries.  scsi.device has a resident
 * tag only: on the reference no drive hangs on it, so it is no device there.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/libraries.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static void text(const char *s)
{
    if (!s) {
        probe_s("NULL");
        return;
    }
    probe_ch('"');
    for (; *s; s++) {
        if (*s == '\r')
            probe_s("\\r");
        else if (*s == '\n')
            probe_s("\\n");
        else
            probe_ch(*s);
    }
    probe_ch('"');
}

int main(void)
{
    static const char *const names[] = {
        "audio.device", "console.device", "gameport.device", "input.device", "keyboard.device",
        "ramdrive.device", "timer.device", "trackdisk.device", "scsi.device",
    };
    struct MsgPort *port = CreateMsgPort();
    int i;

    for (i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++) {
        struct Resident *r = FindResident((STRPTR)names[i]);
        struct Library *l;

        probe_s(names[i]);
        if (r) {
            probe_s(": rt_Version ");
            probe_dec(r->rt_Version);
            probe_s(" rt_IdString ");
            text((char *)r->rt_IdString);
        } else
            probe_s(": no resident tag");
        probe_ch('\n');
        if (i == 8)
            break;
        l = (struct Library *)FindName(&SysBase->DeviceList, (STRPTR)names[i]);
        if (!l) {                   /* audio.device comes with its first OpenDevice() */
            struct IORequest *io = (struct IORequest *)CreateIORequest(port, 200);

            if (io && !OpenDevice((STRPTR)names[i], 0, io, 0)) {
                l = (struct Library *)io->io_Device;
                CloseDevice(io);
            }
            DeleteIORequest(io);
        }
        if (!l) {
            probe_s("  not there\n");
            continue;
        }
        probe_s("  ");
        probe_dec(l->lib_Version);
        probe_ch('.');
        probe_dec(l->lib_Revision);
        probe_ch(' ');
        text((char *)l->lib_IdString);
        probe_ch('\n');
    }
    DeleteMsgPort(port);
    return 0;
}
