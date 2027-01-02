/*
 * Probe (Task O2): commodities.library adds its input handler once.  A handler
 * that is added while it is in the list makes the list a loop, and the machine
 * stands still at the next event; lxa's input.device leaves it out and would hide
 * such a fault of the library.  So the probe looks at the commands themselves, in
 * BeginIO() of input.device.
 */
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/interrupts.h>
#include <devices/input.h>
#include "cxprobe.h"

#define N_HANDLERS 16
#define BEGINIO    (-30)

static APTR g_list[N_HANDLERS];
static volatile LONG g_twice;
APTR g_begin_io;

__attribute__((used)) void noted(struct IOStdReq *io)
{
    LONG i, none = -1;

    if (io->io_Command != IND_ADDHANDLER && io->io_Command != IND_REMHANDLER)
        return;
    for (i = 0; i < N_HANDLERS && g_list[i] != io->io_Data; i++)
        if (!g_list[i] && none < 0)
            none = i;
    if (io->io_Command == IND_REMHANDLER) {
        if (i < N_HANDLERS)
            g_list[i] = NULL;
    } else if (i < N_HANDLERS) {
        g_twice++;
        io->io_Command = CMD_INVALID;   /* keep the machine alive */
    } else if (none >= 0)
        g_list[none] = io->io_Data;
}

extern void begin_io(void);
__asm__(
    "\t.text\n\t.even\n"
    "_begin_io:\n\t"
    "movem.l d0-d1/a0-a1,-(sp)\n\t"
    "move.l a1,-(sp)\n\t"
    "jsr _noted\n\t"
    "addq.l #4,sp\n\t"
    "movem.l (sp)+,d0-d1/a0-a1\n\t"
    "move.l _g_begin_io,-(sp)\n\t"
    "rts\n"
);

static CxObj *broker(const char *name, struct MsgPort *port)
{
    struct NewBroker nb;
    LONG err;

    nb.nb_Version = NB_VERSION;
    nb.nb_Name = (STRPTR)name;
    nb.nb_Title = (STRPTR)"Probe handler";
    nb.nb_Descr = (STRPTR)"is added once";
    nb.nb_Unique = NBU_UNIQUE;
    nb.nb_Flags = 0;
    nb.nb_Pri = 0;
    nb.nb_Port = port;
    nb.nb_ReservedChannel = 0;
    return CxBroker(&nb, &err);
}

int main(void)
{
    struct MsgPort *ioport = CreateMsgPort(), *cxport = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(ioport, sizeof(struct IOStdReq));
    CxObj *b[3];
    APTR p;
    LONG i;

    if (!io || !cxport || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0))
        return 20;
    /* a library that is closed goes, so that this sees what its Init does */
    if ((p = AllocMem(0x7ffffff0, MEMF_ANY)))
        FreeMem(p, 0x7ffffff0);
    g_begin_io = SetFunction((struct Library *)io->io_Device, BEGINIO, (APTR)begin_io);
    if (cx_open()) {
        b[0] = broker("ProbeHandler1", cxport);
        b[1] = broker("ProbeHandler2", cxport);
        b[2] = broker("ProbeHandler3", cxport);
        for (i = 0; i < 3; i++)
            P_NULL("broker", b[i]);
        P_LONG("handlers that were added twice", g_twice);
        for (i = 0; i < 3; i++)
            DeleteCxObjAll(b[i]);
        CloseLibrary(CxBase);
    }
    SetFunction((struct Library *)io->io_Device, BEGINIO, g_begin_io);
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(ioport);
    DeleteMsgPort(cxport);
    return 0;
}
