/*
 * Probe (Phase 279): how players end a note and start the next one (Aegis
 * Sonix): DMA off, period 2, DMA on.  Without DMA the sample being played
 * keeps its period, the second one of its word takes the new one, and the
 * channel requests an interrupt.  DMA that comes back starts at the
 * beginning, also when that word has not ended.  A channel takes its
 * registers again, and requests its interrupt, when the last word of the
 * buffer begins.  Period 5000: a word is 44 raster lines.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define CUSTOM ((volatile struct Custom *)0xdff000)
#define PERIOD 5000

static ULONG line(void)
{
    volatile ULONG *vpos = (volatile ULONG *)0xdff004;
    ULONG a, b;
    do {
        a = *vpos;
        b = *vpos;
    } while ((a ^ b) & 0x1ff00);
    return (a >> 8) & 0x1ff;
}

/* raster lines until channel 0 requests its interrupt; at most `most` */
static LONG lines_to_request(LONG most)
{
    ULONG last = line(), l;
    LONG n = 0;
    while (!(CUSTOM->intreqr & INTF_AUD0) && n < most) {
        l = line();
        if (l != last)
            n += l > last ? l - last : l + 313 - last;
        last = l;
    }
    return n;
}

static void wait_lines(LONG n)
{
    ULONG last = line(), l;
    while (n > 0) {
        l = line();
        if (l != last)
            n -= l > last ? l - last : l + 313 - last;
        last = l;
    }
}

static void silence(void)
{
    CUSTOM->dmacon = DMAF_AUD0;
    CUSTOM->aud[0].ac_per = 2;
    CUSTOM->intreq = INTF_AUD0;
    wait_lines(60);
    CUSTOM->intreq = INTF_AUD0;
    wait_lines(2);
    CUSTOM->intreq = INTF_AUD0;
}

static void start(UWORD *sample, UWORD len)
{
    CUSTOM->aud[0].ac_ptr = sample;
    CUSTOM->aud[0].ac_len = len;
    CUSTOM->aud[0].ac_per = PERIOD;
    CUSTOM->aud[0].ac_vol = 0;
    CUSTOM->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_AUD0;
    lines_to_request(10);
    CUSTOM->intreq = INTF_AUD0;
}

int main(int argc, char **argv)
{
    UWORD *sample = AllocMem(64, MEMF_CHIP | MEMF_CLEAR);
    LONG cut, first[2], second[2], third[2];
    int i;
    UWORD intena;

    if (!sample)
        return 20;
    Disable();
    intena = CUSTOM->intenar;
    CUSTOM->intena = INTF_AUD0;

    silence();
    start(sample, 20);
    wait_lines(6);
    CUSTOM->dmacon = DMAF_AUD0;
    CUSTOM->aud[0].ac_per = 2;
    cut = lines_to_request(100);                /* the first sample's rest: 16 */

    for (i = 0; i < 2; i++) {
        silence();
        start(sample, 4);
        wait_lines(6);
        CUSTOM->dmacon = DMAF_AUD0;
        CUSTOM->aud[0].ac_per = 2;
        CUSTOM->intreq = INTF_AUD0;
        if (i == 0)
            wait_lines(3);
        CUSTOM->aud[0].ac_per = PERIOD;
        CUSTOM->dmacon = DMAF_SETCLR | DMAF_AUD0;
        first[i] = lines_to_request(300);
        CUSTOM->intreq = INTF_AUD0;
        second[i] = lines_to_request(300);
        CUSTOM->intreq = INTF_AUD0;
        third[i] = lines_to_request(300);
    }

    silence();
    CUSTOM->intena = INTF_SETCLR | (intena & INTF_AUD0);
    Enable();
    FreeMem(sample, 64);
    P_BOOL("period 2 waits for the sample's end (12..19 lines)", cut >= 12 && cut <= 19);
    for (i = 0; i < 2; i++) {
        P_SECTION(i == 0 ? "DMA back after 3 lines" : "DMA back at once");
        P_BOOL("it starts", first[i] < 4);
        P_BOOL("three words to the next request (129..136 lines)", second[i] >= 129 && second[i] <= 136);
        P_BOOL("then four (172..180 lines)", third[i] >= 172 && third[i] <= 180);
    }
    if (argc > 1) {
        P_LONG("cut", cut);
        for (i = 0; i < 2; i++) { P_LONG("first", first[i]); P_LONG("second", second[i]); P_LONG("third", third[i]); }
    }
    return 0;
}
