/*
 * Probe (Phase 279): a CIA holds one interrupt request, however long the
 * interrupt has to wait.  A 5 kHz timer goes on while its interrupt is held
 * back in one of several ways; when it is let through again, one late
 * interrupt comes, not all that were missed.  "Few" leaves room for those
 * that are due while the program looks.
 *
 * determinism_gtest runs this on the wall clock too, where an idle lxa
 * delivers the interrupts its host slept through.
 */
#include <exec/types.h>
#include <exec/interrupts.h>
#include <hardware/cia.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

#define CUSTOM ((volatile struct Custom *)0xdff000)
#define TALO (*(volatile UBYTE *)0xbfd400)
#define TAHI (*(volatile UBYTE *)0xbfd500)
#define TBLO (*(volatile UBYTE *)0xbfd600)
#define TBHI (*(volatile UBYTE *)0xbfd700)
#define CRA  (*(volatile UBYTE *)0xbfde00)
#define CRB  (*(volatile UBYTE *)0xbfdf00)

#define PERIOD 142              /* E clock ticks: 5 kHz */
#define FEW    20

extern struct ExecBase *SysBase;

static APTR ciab;
static struct Interrupt irq;
static volatile ULONG hits, stall, after;
static volatile UWORD stall_end;

/* timer B runs freely, as a clock that counts down */
static UWORD ticks(void)
{
    UBYTE hi, lo;
    do {
        hi = TBHI;
        lo = TBLO;
    } while (hi != TBHI);
    return (UWORD)((hi << 8) | lo);
}

static void busy(UWORD n)
{
    UWORD t = ticks();
    while ((UWORD)(t - ticks()) < n)
        ;
}

static void handler(void)
{
    hits++;
    if (stall == 1) {           /* takes 50 periods, once */
        busy(50 * PERIOD);
        stall_end = ticks();
        stall = 2;
    } else if (stall == 2) {
        if ((UWORD)(stall_end - ticks()) < 5 * PERIOD)
            after++;
        else
            stall = 3;
    }
}

/* cia.resource: AddICRVector -6, RemICRVector -12, AbleICR -18 */
#define CIA_CALL(lvo, arg) ({ \
    register APTR a6 __asm("a6") = ciab; \
    register LONG d0 __asm("d0") = (arg); \
    register struct Interrupt *a1 __asm("a1") = &irq; \
    __asm volatile ("jsr " #lvo "(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory"); \
    d0; })

static UWORD let_through;       /* ticks() when it was */

/* Printed when the timer is off: the reference's file system waits for the
 * host with the same EXTER interrupt, and a Write() then hung now and then. */
static struct { const char *how; BOOL few, go_on; } seen[5];
static int nseen;

static void look(const char *how, ULONG before)
{
    volatile int i;
    ULONG n;

    for (i = 0; i < 20; i++)
        ;
    n = hits - before;
    /* other tasks may have had something to do first */
    n -= (UWORD)(let_through - ticks()) / PERIOD;
    seen[nseen].how = how;
    seen[nseen].few = (LONG)n <= FEW;
    n = hits;
    Delay(10);
    seen[nseen++].go_on = hits - n > FEW;
}

int main(void)
{
    ULONG n;
    BOOL none;
    int i;

    ciab = OpenResource((STRPTR)"ciab.resource");
    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Name = (char *)"probe-cialate";
    irq.is_Code = (VOID (*)())handler;
    CRB = 0;
    TBLO = 0xff;
    TBHI = 0xff;
    CRB = CIACRBF_START | CIACRBF_LOAD;
    if (CIA_CALL(-6, CIAICRB_TA)) {
        probe_s("owned by the system\n");
        probe_flush();
        return 0;
    }
    CRA = 0;
    TALO = PERIOD - 1;
    TAHI = 0;
    CRA = CIACRAF_START | CIACRAF_LOAD;
    Delay(10);

    CUSTOM->intena = INTF_EXTER;
    n = hits;
    Delay(100);
    none = hits == n;
    let_through = ticks();
    CUSTOM->intena = INTF_SETCLR | INTF_EXTER;
    look("EXTER off in INTENA", n);

    Disable();
    n = hits;
    busy(60000);
    let_through = ticks();
    Enable();
    look("Disable()", n);

    CIA_CALL(-18, CIAICRF_TA);
    n = hits;
    Delay(50);
    let_through = ticks();
    CIA_CALL(-18, CIAICRF_SETCLR | CIAICRF_TA);
    look("AbleICR() off and on", n);

    CRA = 0;
    n = hits;
    Delay(50);
    let_through = ticks();
    CRA = CIACRAF_START;
    look("timer stopped and started", n);

    CIA_CALL(-12, CIAICRB_TA);
    n = hits;
    Delay(50);
    let_through = ticks();
    CIA_CALL(-6, CIAICRB_TA);
    look("handler removed and added", n);

    stall = 1;
    Delay(20);

    CRA = 0;
    CRB = 0;
    CIA_CALL(-12, CIAICRB_TA);

    P_BOOL("none while EXTER is off", none);
    for (i = 0; i < nseen; i++) {
        P_SECTION(seen[i].how);
        P_BOOL("few at once", seen[i].few);
        P_BOOL("and they go on", seen[i].go_on);
    }
    P_SECTION("handler that takes 50 periods");
    P_LONG("stall", stall);
    P_BOOL("few in the 5 periods after it", after <= 7);
    probe_flush();
    return 0;
}
