/*
 * Probe: a program's own handlers for the interrupts of Paula's channels,
 * installed with SetIntVector().  ProTracker 4.1 starts its notes in them: it
 * stops a channel, gives it period 1 and has the next interrupt start the new
 * sample.  Everything is played with volume 0.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

#define CUSTOM ((volatile struct Custom *)0xdff000)

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static volatile ULONG g_hits[4], g_calls;
static volatile UBYTE g_order[8];
static struct { ULONG d1; APTR a0, a5, a6; } g_regs;
static volatile BOOL g_restart;
static UWORD *g_sample;

/* the entry hands the registers over as exec set them */
void handler(void);
__asm__("\t.text\n\t.even\n_handler:\n"
        "\tmovem.l d1/a0/a1/a5/a6,-(sp)\n\tjsr _handler_c\n\tlea 20(sp),sp\n\trts\n");

void handler_c(ULONG d1, APTR a0, ULONG channel, APTR a5, APTR a6);
__attribute__((used)) void handler_c(ULONG d1, APTR a0, ULONG channel, APTR a5, APTR a6)
{
    if (!g_calls) {
        g_regs.d1 = d1;
        g_regs.a0 = a0;
        g_regs.a5 = a5;
        g_regs.a6 = a6;
    }
    CUSTOM->intreq = INTF_AUD0 << channel;
    if (g_calls < sizeof(g_order))
        g_order[g_calls] = (UBYTE)channel;
    g_calls++;
    g_hits[channel]++;
    if (g_restart) {            /* the channel has stopped: a new sample */
        g_restart = FALSE;
        CUSTOM->aud[channel].ac_ptr = g_sample;
        CUSTOM->aud[channel].ac_len = 100;
        CUSTOM->aud[channel].ac_per = 500;
        CUSTOM->dmacon = DMAF_SETCLR | DMAF_MASTER | (DMAF_AUD0 << channel);
    }
}

/* the beam's line; both registers in one read, and until two reads agree */
static ULONG beam(void)
{
    volatile ULONG *vpos = (volatile ULONG *)0xdff004;
    ULONG a, b;

    do {
        a = *vpos;
        b = *vpos;
    } while ((a ^ b) & 0x1ff00);
    return (a >> 8) & 0x1ff;
}

/* raster lines until AUD0 asks, -1: not within some frames */
static LONG lines_to_request(void)
{
    ULONG last = beam(), lines = 0, now;

    while (!(CUSTOM->intreqr & INTF_AUD0)) {
        now = beam();
        lines += now >= last ? now - last : now + 313 - last;
        if (lines > 1500)
            return -1;
        last = now;
    }
    return (LONG)lines;
}

static void forget(void)
{
    LONG i;

    for (i = 0; i < 4; i++)
        g_hits[i] = 0;
    g_calls = 0;
}

int main(void)
{
    static struct Interrupt irq[4];
    struct Interrupt *old[4];
    LONG i, n, first;

    g_sample = AllocMem(256, MEMF_CHIP | MEMF_CLEAR);
    if (!g_sample)
        return 20;
    CUSTOM->intena = INTF_AUD0 | INTF_AUD1 | INTF_AUD2 | INTF_AUD3;
    CUSTOM->dmacon = DMAF_AUD0 | DMAF_AUD1 | DMAF_AUD2 | DMAF_AUD3;
    Delay(2);
    CUSTOM->intreq = INTF_AUD0 | INTF_AUD1 | INTF_AUD2 | INTF_AUD3;
    for (i = 0; i < 4; i++) {
        irq[i].is_Node.ln_Type = NT_INTERRUPT;
        irq[i].is_Node.ln_Name = (char *)"audiohandler";
        irq[i].is_Data = (APTR)i;
        irq[i].is_Code = (VOID (*)())handler;
        old[i] = SetIntVector(INTB_AUD0 + i, &irq[i]);
        CUSTOM->aud[i].ac_vol = 0;
    }
    P_LONG("enabled by SetIntVector", (CUSTOM->intenar >> INTB_AUD0) & 15);

    P_SECTION("the program sets INTREQ");
    CUSTOM->intreq = INTF_SETCLR | INTF_AUD0;
    Delay(2);
    P_LONG("not enabled", g_calls);
    CUSTOM->intena = INTF_SETCLR | INTF_AUD0;
    for (n = 0; !g_calls && n < 100; n++)
        (void)CUSTOM->vhposr;
    P_LONG("enabled, at once", g_calls);
    P_LONG("d1", g_regs.d1);
    P_BOOL("a0 is the chips", g_regs.a0 == (APTR)CUSTOM);
    P_BOOL("a5 is the code", g_regs.a5 == (APTR)handler);
    P_BOOL("a6 is SysBase", g_regs.a6 == (APTR)SysBase);

    forget();
    Disable();
    CUSTOM->intena = INTF_SETCLR | INTF_AUD0 | INTF_AUD1 | INTF_AUD2 | INTF_AUD3;
    CUSTOM->intreq = INTF_SETCLR | INTF_AUD0 | INTF_AUD1 | INTF_AUD2 | INTF_AUD3;
    P_LONG("four in Disable()", g_calls);
    Enable();
    for (n = 0; g_calls < 4 && n < 100; n++)
        (void)CUSTOM->vhposr;
    P_LONG("after Enable()", g_calls);
    P_LONG("order", g_order[0] * 1000L + g_order[1] * 100 + g_order[2] * 10 + g_order[3]);
    CUSTOM->intena = INTF_AUD1 | INTF_AUD2 | INTF_AUD3;

    P_SECTION("a sample of 200 bytes that repeats, period 500");
    CUSTOM->aud[0].ac_ptr = g_sample;
    CUSTOM->aud[0].ac_len = 100;
    CUSTOM->aud[0].ac_per = 500;
    forget();
    CUSTOM->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_AUD0;
    Delay(50);
    n = g_hits[0];
    P_BOOL("a request for each round (34..38 a second)", n >= 34 && n <= 38);

    P_SECTION("stop, period 1, the interrupt starts the next sample");
    CUSTOM->intena = INTF_AUD0;
    CUSTOM->intreq = INTF_AUD0;
    CUSTOM->dmacon = DMAF_AUD0;
    CUSTOM->aud[0].ac_per = 1;
    forget();
    g_restart = TRUE;
    CUSTOM->intena = INTF_SETCLR | INTF_AUD0;
    for (n = 0; g_restart && n < 20000; n++)
        (void)CUSTOM->vhposr;
    P_BOOL("comes without waiting for a frame", n < 2000);
    Delay(1);
    P_BOOL("the DMA is on", (CUSTOM->dmaconr & DMAF_AUD0) != 0);

    CUSTOM->intena = INTF_AUD0;
    CUSTOM->dmacon = DMAF_AUD0;
    Delay(2);
    CUSTOM->intreq = INTF_AUD0;

    P_SECTION("the DMA starts with the next raster line");
    CUSTOM->aud[0].ac_per = 1;
    Disable();
    CUSTOM->dmacon = DMAF_SETCLR | DMAF_AUD0;
    CUSTOM->intreq = INTF_AUD0;         /* too early to take it back */
    CUSTOM->aud[0].ac_per = 500;        /* in time for the first word */
    first = lines_to_request();
    CUSTOM->intreq = INTF_AUD0;
    n = lines_to_request();
    P_BOOL("the request (0..3 lines)", first >= 0 && first <= 3);
    P_BOOL("the next with the last of 100 words (432..442 lines)", n >= 432 && n <= 442);
    CUSTOM->dmacon = DMAF_AUD0;
    Enable();
    Delay(2);
    CUSTOM->intreq = INTF_AUD0;

    for (i = 0; i < 4; i++)
        SetIntVector(INTB_AUD0 + i, old[i]);
    FreeMem(g_sample, 256);
    return 0;
}
