/*
 * Probe (Task S24): the time-of-day counter of CIA-A counts the frames; it
 * stands still for the reader from the high byte to the low one.  SysInfo
 * waits for 60 of them inside Forbid().
 */
#include <exec/types.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

#define TODLOW  (*(volatile UBYTE *)0xbfe801)
#define TODMID  (*(volatile UBYTE *)0xbfe901)
#define TODHI   (*(volatile UBYTE *)0xbfea01)

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static ULONG tod(void)
{
    ULONG t = (ULONG)TODHI << 16;
    t |= (ULONG)TODMID << 8;
    return t | TODLOW;
}

/* the counter's tick is not timer.device's: one more or less */
static void about(const char *label, LONG d, LONG want)
{
    P_STR(label, d >= want - 1 && d <= want + 1 ? "as expected" : "other");
}

int main(void)
{
    ULONG a, b, i;
    UBYTE low;

    P_SECTION("CIA-A's time of day");
    Delay(2);
    a = tod();
    Delay(25);
    b = tod();
    about("25 frames", b - a, 25);

    a = tod();
    b = TODHI;                          /* from here on the reader sees one moment */
    Delay(10);
    b = b << 16 | (ULONG)TODMID << 8;
    b |= TODLOW;
    P_BOOL("held from the high byte on", b - a <= 1);
    about("after the low byte", tod() - a, 10);

    low = TODLOW;
    Delay(10);
    about("the low byte alone", (UBYTE)(TODLOW - low), 10);

    Forbid();
    a = tod();
    for (i = 0; i < 4000000 && tod() - a < 10; i++)
        ;
    P_BOOL("runs inside Forbid()", tod() - a >= 10);
    Permit();
    Disable();
    a = tod();
    for (i = 0; i < 4000000 && tod() == a; i++)
        ;
    P_BOOL("runs inside Disable()", tod() != a);
    Enable();
    return 0;
}
