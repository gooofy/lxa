/*
 * CIAClock <hz> <seconds> - counts the interrupts of a CIA timer
 *
 * Runs timer A of CIA-B at the given rate for the given time, asleep in
 * Delay() meanwhile, and prints how many interrupts came.  Used by
 * determinism_gtest: emulated time while a CIA interrupts, and on the wall
 * clock interrupts that come faster than the host sleeps.
 */
#include <exec/types.h>
#include <exec/interrupts.h>
#include <hardware/cia.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define ECLOCK_HZ 709379
#define TALO (*(volatile UBYTE *)0xbfd400)
#define TAHI (*(volatile UBYTE *)0xbfd500)
#define CRA  (*(volatile UBYTE *)0xbfde00)

static volatile ULONG hits;

static void handler(void)
{
    hits++;
}

/* AddICRVector (-6), RemICRVector (-12) */
static LONG icr_vector(APTR res, BOOL add, struct Interrupt *irq)
{
    register APTR a6 __asm("a6") = res;
    register LONG d0 __asm("d0") = CIAICRB_TA;
    register struct Interrupt *a1 __asm("a1") = irq;
    if (add)
        __asm volatile ("jsr -6(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
    else
        __asm volatile ("jsr -12(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
    return d0;
}

int main(void)
{
    static struct Interrupt irq;
    LONG args[2] = { 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"HZ/A/N,SECONDS/A/N", args, NULL);
    APTR ciab = OpenResource((STRPTR)"ciab.resource");
    LONG hz, seconds, latch;

    if (!rd || !ciab)
        return 20;
    hz = *(LONG *)args[0];
    seconds = *(LONG *)args[1];
    FreeArgs(rd);

    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Name = (char *)"CIAClock";
    irq.is_Code = (VOID (*)())handler;
    if (icr_vector(ciab, TRUE, &irq))
        return 20;
    latch = ECLOCK_HZ / hz - 1;
    CRA = 0;
    TALO = (UBYTE)latch;
    TAHI = (UBYTE)(latch >> 8);
    CRA = CIACRAF_START | CIACRAF_LOAD;
    Delay(50 * seconds);
    CRA = 0;
    icr_vector(ciab, FALSE, &irq);
    Printf((STRPTR)"interrupts = %ld\n", hits);
    return 0;
}
