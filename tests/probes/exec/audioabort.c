/*
 * Probe (Phase 279): AbortIO() of audio.device writes that wait behind one
 * without an end, which plays the shortest buffer: a word, over and over.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/errors.h>
#include <devices/audio.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define WRITES 16

static struct IOAudio wr[WRITES];

int main(void)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    BYTE *sample = AllocMem(2, MEMF_CHIP | MEMF_CLEAR);
    UBYTE mask = 1;
    LONG i, aborted = 0;

    if (!port || !sample)
        return 20;
    wr[0].ioa_Request.io_Message.mn_ReplyPort = port;
    wr[0].ioa_Request.io_Message.mn_Length = sizeof(wr[0]);
    wr[0].ioa_Data = &mask;
    wr[0].ioa_Length = 1;
    if (OpenDevice("audio.device", 0, (struct IORequest *)&wr[0], 0))
        return 20;
    for (i = 1; i < WRITES; i++)
        memcpy(&wr[i], &wr[0], sizeof(wr[0]));
    for (i = 0; i < WRITES; i++)
    {
        wr[i].ioa_Request.io_Command = CMD_WRITE;
        wr[i].ioa_Request.io_Flags = ADIOF_PERVOL;
        wr[i].ioa_Data = (UBYTE *)sample;
        wr[i].ioa_Length = 2;
        wr[i].ioa_Period = 113;
        wr[i].ioa_Volume = 0;
        wr[i].ioa_Cycles = i ? 1 : 0;
        BeginIO((struct IORequest *)&wr[i]);
    }
    Delay(5);

    for (i = 1; i < WRITES; i++)
    {
        AbortIO((struct IORequest *)&wr[i]);
        WaitIO((struct IORequest *)&wr[i]);
        aborted += wr[i].ioa_Request.io_Error == IOERR_ABORTED;
    }
    P_LONG("waiting writes aborted", aborted);
    P_LONG("the first has ended", CheckIO((struct IORequest *)&wr[0]) != NULL);
    AbortIO((struct IORequest *)&wr[0]);
    WaitIO((struct IORequest *)&wr[0]);

    CloseDevice((struct IORequest *)&wr[0]);
    FreeMem(sample, 2);
    DeletePort(port);
    return 0;
}
