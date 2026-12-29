/*
 * Probe (Task S19): the devices AmigaOS 3.1 loads from DEVS: right after boot.
 * None is a ROM resident; parallel, printer and narrator.device are not in
 * memory until a program opens them.  narrator.device is not on 3.1's disks at
 * all, but was on those of 1.x and 2.0, so lxa has it.
 * clipboard.device (ConClip) and serial.device (the reference's agent) are open
 * on the reference: not printed.
 *
 * Capture it on a freshly booted reference: on its own (--filter), as other
 * programs of a run leave the devices they opened in memory.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

int main(void)
{
    static const char *const devs[] = {
        "clipboard.device", "serial.device", "parallel.device", "printer.device", "narrator.device",
    };
    int i;

    for (i = 0; i < (int)(sizeof(devs) / sizeof(devs[0])); i++) {
        struct Node *n;

        P_SECTION(devs[i]);
        P_NULL("FindResident", FindResident((STRPTR)devs[i]));
        Forbid();
        n = FindName(&SysBase->DeviceList, (STRPTR)devs[i]);
        Permit();
        if (i >= 2)
            P_BOOL("in DeviceList", n != NULL);
    }
    return 0;
}
