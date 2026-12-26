/*
 * Probe (Phase 279): the power LED, bit 1 of CIA-A's port A, also switches
 * the audio filter: 0 is bright and filtered.  That is how the system
 * leaves it, and programs change it with bset/bclr or read-modify-write.
 */
#include <exec/types.h>
#include <hardware/cia.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define PRA (*(volatile UBYTE *)0xbfe001)

int main(void)
{
    UBYTE boot = PRA, off, on;

    Disable();
    PRA |= CIAF_LED;
    off = PRA;
    PRA &= ~CIAF_LED;
    on = PRA;
    PRA = (on & ~CIAF_LED) | (boot & CIAF_LED);
    Enable();
    P_LONG("LED and overlay bits after boot", boot & (CIAF_LED | CIAF_OVERLAY));
    P_LONG("LED bit set", off & (CIAF_LED | CIAF_OVERLAY));
    P_LONG("LED bit cleared", on & (CIAF_LED | CIAF_OVERLAY));
    P_BOOL("mouse button not pressed", boot & CIAF_GAMEPORT0);
    return 0;
}
