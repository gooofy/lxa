/*
 * Probe (Task S1): battclock.resource, the clock that runs on a battery.
 * ReadBattClock() is the time in seconds since 1978.  What the clock of the
 * reference says differs from run to run, and writing does nothing there
 * (FS-UAE): tests/exec/battclock has what the autodoc says about that.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static ULONG read_clock(struct Library *base)
{
    register ULONG secs __asm("d0");
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr -12(a6)" : "=r"(secs) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return secs;
}

int main(void)
{
    struct Library *base = (struct Library *)OpenResource((CONST_STRPTR)"battclock.resource");
    ULONG a, b;

    P_NULL("OpenResource(battclock.resource)", base);
    if (!base)
        return 0;
    a = read_clock(base);
    b = read_clock(base);
    P_BOOL("the clock is set (after 1995)", a > 536457600UL);
    P_BOOL("read twice in a row: at most a second apart", b - a <= 1);
    return 0;
}
