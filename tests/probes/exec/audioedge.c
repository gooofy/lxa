/*
 * Probe (Phase 279): audio.device writes at the edges: period 0, more bytes
 * than AUDxLEN can count, and queued writes shorter than a frame.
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

#define WRITES 24

static struct Device *timer = NULL;
static struct IOAudio wr[WRITES], ctl;
static BYTE *sample = NULL;

static ULONG ticks(void)
{
    struct EClockVal ev;
    register struct Device *a6 __asm("a6") = timer;
    register struct EClockVal *a0 __asm("a0") = &ev;
    __asm volatile ("jsr -60(a6)" : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
    return ev.ev_lo;
}

static void start(int i, ULONG length, UWORD period, UWORD cycles)
{
    wr[i].ioa_Request.io_Command = CMD_WRITE;
    wr[i].ioa_Request.io_Flags = ADIOF_PERVOL;
    wr[i].ioa_Data = (UBYTE *)sample;
    wr[i].ioa_Length = length;
    wr[i].ioa_Period = period;
    wr[i].ioa_Volume = 0;
    wr[i].ioa_Cycles = cycles;
    BeginIO((struct IORequest *)&wr[i]);
}

static void took(const char *what, ULONG since, LONG lo, LONG hi)
{
    LONG t = (LONG)((ticks() - since) / 709);
    P_BOOL(what, t >= lo && t <= hi);
}

static void one(const char *what, ULONG length, UWORD period, UWORD cycles, LONG lo, LONG hi)
{
    ULONG t = ticks();
    start(0, length, period, cycles);
    WaitIO((struct IORequest *)&wr[0]);
    P_LONG("error", wr[0].ioa_Request.io_Error);
    took(what, t, lo, hi);
}

int main(int argc, char **argv)
{
    static struct timerequest tr;
    struct MsgPort *port = CreatePort(NULL, 0);
    UBYTE mask = 1;
    ULONG t;
    int i;

    sample = AllocMem(200000, MEMF_CHIP | MEMF_CLEAR);
    if (!port || !sample || OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    timer = tr.tr_node.io_Device;
    wr[0].ioa_Request.io_Message.mn_ReplyPort = port;
    wr[0].ioa_Request.io_Message.mn_Length = sizeof(wr[0]);
    wr[0].ioa_Data = &mask;
    wr[0].ioa_Length = 1;
    if (OpenDevice("audio.device", 0, (struct IORequest *)&wr[0], 0))
        return 20;
    for (i = 1; i < WRITES; i++)
        memcpy(&wr[i], &wr[0], sizeof(wr[0]));

    /* the longest period, not the shortest one */
    P_SECTION("period 0");
    start(0, 32, 0, 1);
    Delay(10);
    P_LONG("done", CheckIO((struct IORequest *)&wr[0]) != NULL);
    ctl = wr[0];
    ctl.ioa_Request.io_Command = CMD_FLUSH;
    ctl.ioa_Request.io_Flags = IOF_QUICK;
    ctl.ioa_Request.io_Unit = (struct Unit *)1;
    t = ticks();
    DoIO((struct IORequest *)&ctl);
    WaitIO((struct IORequest *)&wr[0]);
    took("CMD_FLUSH ends it", t, 0, 40);

    P_SECTION("more than 131072 bytes");        /* the upper bits are lost */
    one("131074", 131074, 124, 1, 0, 40);
    one("200000", 200000, 124, 1, 2390, 2460);

    P_SECTION("short writes");
    t = ticks();
    for (i = 0; i < WRITES; i++)
        start(i, 128, (i & 1) ? 137 : 136, 1);
    for (i = 0; i < WRITES; i++)
        WaitIO((struct IORequest *)&wr[i]);
    took("24 writes of 5 ms", t, 110, 145);

    CloseDevice((struct IORequest *)&wr[0]);
    CloseDevice((struct IORequest *)&tr);
    FreeMem(sample, 200000);
    DeletePort(port);
    return 0;
}
