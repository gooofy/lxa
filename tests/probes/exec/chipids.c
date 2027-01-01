/*
 * Probe (Task S1): the registers by which programs (SysInfo, Scout) tell the
 * chips of an A4000: Alice in VPOSR, Lisa in $DFF07C, and the two gate arrays,
 * Ramsey and Gary, at $DE0000.
 *
 * Every byte of $DE0000-$DE7FFF answers.  The two lowest bits of the address
 * select: 0 is $FF, 1 and 2 are $7F, and at 3 is a register of Ramsey, which
 * bits 6 and 7 select: its control register, its revision, two that are not
 * there.  Gary's id is read one bit at a time, from bit 7 of $DE1002.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static void bytes(ULONG at)
{
    int i;

    probe_hex(at, 6);
    probe_s(" =");
    for (i = 0; i < 8; i++) {
        probe_ch(' ');
        probe_hex(((volatile UBYTE *)at)[i], 2);
    }
    probe_ch('\n');
}

int main(void)
{
    static const ULONG at[] = {
        0xde0000, 0xde0008, 0xde0038, 0xde0040, 0xde0078, 0xde0080, 0xde00c0, 0xde0100, 0xde0140,
        0xde1000, 0xde1040, 0xde2000, 0xde7ff8, 0xde8000, 0xdefff8
    };
    static const UBYTE values[] = { 0xff, 0x00, 0x02 };
    volatile UBYTE *control = (UBYTE *)0xde0003, *revision = (UBYTE *)0xde0043, *gary = (UBYTE *)0xde1002;
    UBYTE old, got[3], mirror;
    int i, id;

    P_SECTION("Alice and Lisa");
    P_HEX("VPOSR: chip id", (*(volatile UWORD *)0xdff004 >> 8) & 0x7f);
    P_HEX("$DFF07C: low byte", *(volatile UWORD *)0xdff07c & 0xff);

    P_SECTION("the gate arrays");
    for (i = 0; i < (int)(sizeof(at) / sizeof(at[0])); i++)
        bytes(at[i]);

    P_SECTION("Ramsey");
    Disable();
    old = *control;
    for (i = 0; i < 3; i++) {
        *control = values[i];
        got[i] = *control;
    }
    mirror = *(volatile UBYTE *)0xde0103;
    *control = old;
    Enable();
    for (i = 0; i < 3; i++) {
        probe_s("control: written ");
        probe_hex(values[i], 2);
        probe_s(", read ");
        probe_hex(got[i], 2);
        probe_ch('\n');
    }
    P_HEX("read at the next place", mirror);
    P_HEX("as before", *control);
    *revision = 0;
    P_HEX("revision, after a write", *revision);

    P_SECTION("Gary");
    *gary = 0;
    for (id = i = 0; i < 8; i++)
        id = id << 1 | *gary >> 7;
    P_HEX("id", id);
    return 0;
}
