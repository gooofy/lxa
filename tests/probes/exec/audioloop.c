/*
 * Probe (Phase 279): audio.device writes that are not simply played to
 * their end.  ioa_Cycles 0 plays until ADCMD_FINISH, CMD_FLUSH or AbortIO()
 * ends it, a write queued behind it plays after ADCMD_FINISH; without
 * ADIOF_PERVOL a write takes the period of the one before; the shortest
 * periods.  Timing is printed as "within the expected range" only.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/audio.h>
#include <devices/timer.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define SAMPLES 2000

static struct Device *timer = NULL;
static struct IOAudio wr[2], ctl;
static BYTE *sample = NULL;
static int show = 0;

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

static void start(int i, UWORD period, UWORD cycles, UBYTE flags)
{
    wr[i].ioa_Request.io_Command = CMD_WRITE;
    wr[i].ioa_Request.io_Flags = flags;
    wr[i].ioa_Data = (UBYTE *)sample;
    wr[i].ioa_Length = SAMPLES;
    wr[i].ioa_Period = period;
    wr[i].ioa_Volume = 0;
    wr[i].ioa_Cycles = cycles;
    wr[i].ioa_Request.io_Message.mn_Node.ln_Type = NT_MESSAGE;
    BeginIO((struct IORequest *)&wr[i]);
}

static void control(UWORD command)
{
    ctl.ioa_Request.io_Command = command;
    ctl.ioa_Request.io_Flags = IOF_QUICK;
    ctl.ioa_Request.io_Unit = (struct Unit *)1;
    BeginIO((struct IORequest *)&ctl);
    if (!(ctl.ioa_Request.io_Flags & IOF_QUICK))
        WaitIO((struct IORequest *)&ctl);
    P_LONG("control error", ctl.ioa_Request.io_Error);
}

static void took(const char *what, ULONG since, LONG lo, LONG hi)
{
    LONG ms = ms_since(since);
    P_BOOL(what, ms >= lo && ms <= hi);
    if (show) P_LONG("ms", ms);
}

static LONG done(int i)
{
    return CheckIO((struct IORequest *)&wr[i]) != NULL;
}

int main(int argc, char **argv)
{
    static struct timerequest tr;
    static UWORD periods[] = { 124, 113, 2 };
    struct MsgPort *port = CreatePort(NULL, 0);
    UBYTE mask = 1;
    ULONG t;
    int i;

    show = argc > 1;
    sample = AllocMem(SAMPLES, MEMF_CHIP | MEMF_CLEAR);
    if (!port || !sample || OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    timer = tr.tr_node.io_Device;
    wr[0].ioa_Request.io_Message.mn_ReplyPort = port;
    wr[0].ioa_Request.io_Message.mn_Length = sizeof(wr[0]);
    wr[0].ioa_Data = &mask;
    wr[0].ioa_Length = 1;
    if (OpenDevice("audio.device", 0, (struct IORequest *)&wr[0], 0))
        return 20;
    memcpy(&wr[1], &wr[0], sizeof(wr[0]));
    memcpy(&ctl, &wr[0], sizeof(wr[0]));

    P_SECTION("cycles 0, ADCMD_FINISH");
    start(0, 200, 0, ADIOF_PERVOL);             /* 113 ms a cycle */
    start(1, 500, 1, ADIOF_PERVOL);             /* 282 ms */
    Delay(25);
    P_LONG("first done", done(0));
    P_LONG("second done", done(1));
    t = ticks();
    control(ADCMD_FINISH);
    WaitIO((struct IORequest *)&wr[0]);
    P_LONG("first error", wr[0].ioa_Request.io_Error);
    took("the first ends at once", t, 0, 40);
    WaitIO((struct IORequest *)&wr[1]);
    P_LONG("second error", wr[1].ioa_Request.io_Error);
    took("the second plays then", t, 270, 330);

    P_SECTION("cycles 0, other ends");
    for (i = 0; i < 3; i++) {
        start(0, 200, 0, ADIOF_PERVOL);
        Delay(15);
        P_LONG("done", done(0));
        t = ticks();
        if (i == 0)
            AbortIO((struct IORequest *)&wr[0]);
        else
            control(i == 1 ? CMD_FLUSH : CMD_RESET);
        WaitIO((struct IORequest *)&wr[0]);
        took(i == 0 ? "AbortIO ends it" : i == 1 ? "CMD_FLUSH ends it" : "CMD_RESET ends it", t, 0, 40);
    }

    P_SECTION("without ADIOF_PERVOL");
    start(0, 500, 1, ADIOF_PERVOL);
    WaitIO((struct IORequest *)&wr[0]);
    t = ticks();
    start(0, 200, 1, 0);
    WaitIO((struct IORequest *)&wr[0]);
    /* 3.1 takes one or two cycles, by when the write comes; at 200 a cycle
     * would be 113 ms */
    took("the period before", t, 270, 600);

    P_SECTION("short periods");                 /* DMA: two samples per raster line */
    for (i = 0; i < 3; i++) {
        t = ticks();
        start(0, periods[i], 16, ADIOF_PERVOL);
        WaitIO((struct IORequest *)&wr[0]);
        P_LONG("period", periods[i]);
        took("16 cycles", t, i ? 1015 : 1110, i ? 1065 : 1160);
    }

    CloseDevice((struct IORequest *)&wr[0]);
    CloseDevice((struct IORequest *)&tr);
    FreeMem(sample, SAMPLES);
    DeletePort(port);
    return 0;
}
