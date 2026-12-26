/*
 * PlaySound registers|device|short|refill
 *
 * registers, device: the same sounds on both ways to Paula.
 *
 * A square wave of 32 samples:  half a second on channel 0 at period 254
 * (436 Hz, volume 64), then half a second on channel 1 at period 400 (277 Hz,
 * volume 32), then on both.  "registers" writes AUDxLC/LEN/PER/VOL and DMACON,
 * "device" uses audio.device: a write of several cycles with a queued one
 * behind it, and writes with ioa_Cycles 0 that CMD_FLUSH and CloseDevice()
 * end.
 *
 * short: 24 queued writes of 5 ms, one wave each, by turns loud and soft.
 *
 * refill: 20 writes of 60 ms from two buffers, each filled again when its
 * write comes back, by turns high and low; the first sample of each is 0.
 *
 * Used by sound_gtest, which measures lxa's mix.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/audio.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define CUSTOM ((volatile struct Custom *)0xdff000)
#define LENGTH 32

static BYTE *wave = NULL;
static struct IOAudio io[24];

static void on(int ch, UWORD period, UWORD volume)
{
    CUSTOM->aud[ch].ac_ptr = (UWORD *)wave;
    CUSTOM->aud[ch].ac_len = LENGTH / 2;
    CUSTOM->aud[ch].ac_per = period;
    CUSTOM->aud[ch].ac_vol = volume;
    CUSTOM->dmacon = DMAF_SETCLR | DMAF_MASTER | (1 << ch);
}

static void off(int ch)
{
    CUSTOM->dmacon = 1 << ch;
}

static void registers(void)
{
    on(0, 254, 64);
    Delay(25);
    off(0);
    on(1, 400, 32);
    Delay(25);
    on(0, 254, 64);
    Delay(25);
    off(0);
    off(1);
    /* the audio requests were nobody's */
    CUSTOM->intreq = INTF_AUD0 | INTF_AUD1;
}

static void play_data(int i, int ch, BYTE *data, ULONG length, UWORD period, UWORD volume, UWORD cycles)
{
    io[i].ioa_Request.io_Command = CMD_WRITE;
    io[i].ioa_Request.io_Flags = ADIOF_PERVOL;
    io[i].ioa_Request.io_Unit = (struct Unit *)(1 << ch);
    io[i].ioa_Data = (UBYTE *)data;
    io[i].ioa_Length = length;
    io[i].ioa_Period = period;
    io[i].ioa_Volume = volume;
    io[i].ioa_Cycles = cycles;
    BeginIO((struct IORequest *)&io[i]);
}

static void play(int i, int ch, UWORD period, UWORD volume, UWORD cycles)
{
    play_data(i, ch, wave, LENGTH, period, volume, cycles);
}

static BOOL open_device(struct MsgPort *port)
{
    static UBYTE mask = 15;
    int i;

    if (!port)
        return FALSE;
    io[0].ioa_Request.io_Message.mn_ReplyPort = port;
    io[0].ioa_Request.io_Message.mn_Length = sizeof(io[0]);
    io[0].ioa_Data = &mask;
    io[0].ioa_Length = 1;
    if (OpenDevice("audio.device", 0, (struct IORequest *)&io[0], 0))
        return FALSE;
    for (i = 1; i < 24; i++)
        memcpy(&io[i], &io[0], sizeof(io[0]));
    return TRUE;
}

static int device(void)
{
    struct MsgPort *port = CreatePort(NULL, 0);

    if (!open_device(port))
        return 20;

    play(0, 0, 254, 64, 109);                   /* 109 cycles: a quarter second */
    play(1, 0, 254, 64, 109);
    WaitIO((struct IORequest *)&io[0]);
    WaitIO((struct IORequest *)&io[1]);
    play(2, 1, 400, 32, 0);
    Delay(25);
    play(0, 0, 254, 64, 0);
    Delay(25);
    io[3].ioa_Request.io_Command = CMD_FLUSH;
    io[3].ioa_Request.io_Unit = (struct Unit *)1;
    DoIO((struct IORequest *)&io[3]);
    WaitIO((struct IORequest *)&io[0]);
    io[3].ioa_Request.io_Unit = (struct Unit *)15;
    CloseDevice((struct IORequest *)&io[3]);    /* ends channel 1 */
    WaitIO((struct IORequest *)&io[2]);
    DeletePort(port);
    return 0;
}

static int short_writes(void)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    int i;

    if (!open_device(port))
        return 20;
    for (i = 0; i < 24; i++)
        play(i, 0, 543, (i & 1) ? 32 : 64, 1);
    for (i = 0; i < 24; i++)
        WaitIO((struct IORequest *)&io[i]);
    CloseDevice((struct IORequest *)&io[0]);
    DeletePort(port);
    return 0;
}

#define BUFFER 532                              /* 60 ms at period 400 */

static int refill(void)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    BYTE *buf = AllocMem(2 * BUFFER, MEMF_CHIP);
    int i;

    if (!buf || !open_device(port))
        return 20;
    for (i = 0; i < 22; i++) {
        BYTE *b = buf + (i & 1) * BUFFER;
        if (i >= 2)
            WaitIO((struct IORequest *)&io[i & 1]);
        if (i >= 20)
            continue;
        memset(b, (i & 1) ? -100 : 100, BUFFER);
        b[0] = 0;
        play_data(i & 1, 0, b, BUFFER, 400, 64, 1);
    }
    CloseDevice((struct IORequest *)&io[2]);
    FreeMem(buf, 2 * BUFFER);
    DeletePort(port);
    return 0;
}

int main(int argc, char **argv)
{
    int i, rc = 0;

    wave = AllocMem(LENGTH, MEMF_CHIP);
    if (!wave || argc < 2)
        return 20;
    for (i = 0; i < LENGTH; i++)
        wave[i] = i < LENGTH / 2 ? 100 : -100;
    if (argv[1][0] == 'd')
        rc = device();
    else if (argv[1][0] == 's')
        rc = short_writes();
    else if (argv[1][2] == 'f')
        rc = refill();
    else
        registers();
    Delay(10);                                  /* nothing plays any more */
    FreeMem(wave, LENGTH);
    return rc;
}
