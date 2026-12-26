/*
 * Probe (Phase 279): how long audio.device's writes take.  A write lasts
 * ioa_Cycles times ioa_Length samples of ioa_Period colour clocks each
 * (3546895 Hz on a PAL machine), and a queued write follows the one before
 * it without a gap: programs time their music by the replies and feed long
 * sounds in pieces.  Timing is printed as "within the expected range" only.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/audio.h>
#include <devices/timer.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define SAMPLES 2000
#define WRITES  8

static struct Device *timer = NULL;
static struct MsgPort *port = NULL;
static struct IOAudio io[WRITES];
static BYTE *sample = NULL;

static ULONG ticks(void)
{
    struct EClockVal ev;
    register struct Device *a6 __asm("a6") = timer;
    register struct EClockVal *a0 __asm("a0") = &ev;
    __asm volatile ("jsr -60(a6)" : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
    return ev.ev_lo;
}

static LONG ms_since(ULONG start)
{
    return (LONG)((ticks() - start) / 709);
}

static void start(int i, ULONG length, UWORD period, UWORD cycles)
{
    io[i].ioa_Request.io_Command = CMD_WRITE;
    io[i].ioa_Request.io_Flags = ADIOF_PERVOL;
    io[i].ioa_Data = (UBYTE *)sample;
    io[i].ioa_Length = length;
    io[i].ioa_Period = period;
    io[i].ioa_Volume = 0;
    io[i].ioa_Cycles = cycles;
    BeginIO((struct IORequest *)&io[i]);
}

static LONG one(ULONG length, UWORD period, UWORD cycles)
{
    ULONG t = ticks();

    start(0, length, period, cycles);
    WaitIO((struct IORequest *)&io[0]);
    return ms_since(t);
}

int main(int argc, char **argv)
{
    static struct timerequest tr;
    UBYTE mask = 1;
    LONG ms, i;
    ULONG t;

    port = CreatePort(NULL, 0);
    sample = AllocMem(SAMPLES, MEMF_CHIP | MEMF_CLEAR);
    if (!port || !sample || OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    timer = tr.tr_node.io_Device;
    io[0].ioa_Request.io_Message.mn_ReplyPort = port;
    io[0].ioa_Request.io_Message.mn_Length = sizeof(io[0]);
    io[0].ioa_Data = &mask;
    io[0].ioa_Length = 1;
    if (OpenDevice("audio.device", 0, (struct IORequest *)&io[0], 0))
        return 20;
    for (i = 1; i < WRITES; i++)
        memcpy(&io[i], &io[0], sizeof(io[0]));

    ms = one(32, 424, 130);                     /* 497 ms */
    P_BOOL("130 cycles of 32 samples, period 424", ms >= 490 && ms <= 530);
    if (argc > 1) P_LONG("ms", ms);
    ms = one(SAMPLES, 500, 1);                  /* 282 ms */
    P_BOOL("one cycle of 2000 samples, period 500", ms >= 275 && ms <= 315);
    if (argc > 1) P_LONG("ms", ms);
    ms = one(SAMPLES, 1000, 3);                 /* 1692 ms */
    P_BOOL("3 cycles of 2000 samples, period 1000", ms >= 1685 && ms <= 1725);
    if (argc > 1) P_LONG("ms", ms);

    t = ticks();                                /* 8 times 85 ms: 677 ms */
    for (i = 0; i < WRITES; i++)
        start(i, SAMPLES, 150, 1);
    for (i = 0; i < WRITES; i++)
        WaitIO((struct IORequest *)&io[i]);
    ms = ms_since(t);
    P_BOOL("8 writes in a row, no gaps", ms >= 670 && ms <= 710);
    if (argc > 1) P_LONG("ms", ms);

    CloseDevice((struct IORequest *)&io[0]);
    CloseDevice((struct IORequest *)&tr);
    FreeMem(sample, SAMPLES);
    DeletePort(port);
    return 0;
}
