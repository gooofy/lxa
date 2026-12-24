/*
 * Probe (Phase 281): events a translator made stay valid until the input
 * handlers behind commodities are done with them, even when meanwhile the
 * broker goes, the library is closed and an allocation fails (which
 * expunges closed libraries).  A handler of priority 0 waits with the
 * translated event while the probe does all that.
 */
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/interrupts.h>
#include <devices/input.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include "cxprobe.h"
#include "../exec/subtask.h"

#define N_EVENTS 4

static struct Task *g_main, *g_input;
static volatile LONG g_seen, g_go, g_held;
static struct { UBYTE cls; UWORD code, qual; } g_after[N_EVENTS];

struct InputEvent *handler_c(struct InputEvent *events);
__attribute__((used)) struct InputEvent *handler_c(struct InputEvent *events)
{
    struct InputEvent *ie;

    if (g_held)
        return events;
    for (ie = events; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_RAWKEY && ie->ie_Code >= 0x20 && ie->ie_Code < 0x20 + N_EVENTS)
            break;
    if (!ie)
        return events;
    g_held = 1;
    g_input = FindTask(NULL);
    Signal(g_main, SIGBREAKF_CTRL_E);
    while (!g_go)
        Wait(SIGBREAKF_CTRL_E);
    for (ie = events; ie && g_seen < N_EVENTS; ie = ie->ie_NextEvent) {
        g_after[g_seen].cls = ie->ie_Class;
        g_after[g_seen].code = ie->ie_Code;
        g_after[g_seen++].qual = ie->ie_Qualifier;
        if ((ULONG)ie->ie_NextEvent & 1)
            break;
    }
    return NULL;
}

struct InputEvent *handler(void);
__asm__(
    "\t.text\n\t.even\n"
    "_handler:\n\t"
    "movem.l d2-d7/a2-a6,-(sp)\n\t"
    "move.l a0,-(sp)\n\t"
    "jsr _handler_c\n\t"
    "addq.l #4,sp\n\t"
    "movem.l (sp)+,d2-d7/a2-a6\n\t"
    "rts\n"
);

/* AmigaOS 3.1 makes this task wait until the handler is done: DeleteCxObjAll()
 * or CloseLibrary() does not return before */
static CxObj *g_broker;
static volatile LONG g_flushed;

static void flusher(void)
{
    static ULONG *fill[256];
    LONG i, k;
    APTR p;

    DeleteCxObjAll(g_broker);
    CloseLibrary(CxBase);
    p = AllocMem(0x7ffffff0, MEMF_ANY);
    if (p)
        FreeMem(p, 0x7ffffff0);
    /* use what was freed */
    for (i = 0; i < 256; i++) {
        fill[i] = AllocMem(16 + (i % 32) * 8, MEMF_ANY);
        for (k = 0; fill[i] && k < 4 + (i % 32) * 2; k++)
            fill[i][k] = 0xa5a5a5a5;
    }
    for (i = 0; i < 256; i++)
        if (fill[i])
            FreeMem(fill[i], 16 + (i % 32) * 8);
    Forbid();
    g_flushed = 1;
}

int main(void)
{
    struct MsgPort *ioport = CreateMsgPort(), *wport = CreateMsgPort(), *cxport = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(ioport, sizeof(struct IOStdReq));
    struct IOStdReq *wio = (struct IOStdReq *)CreateIORequest(wport, sizeof(struct IOStdReq));
    static struct Interrupt is;
    static struct InputEvent ev, out[N_EVENTS];
    struct NewBroker nb;
    CxObj *broker, *filter;
    LONG err, i;

    g_main = FindTask(NULL);
    if (!io || !wio || !cxport || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0) ||
        OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)wio, 0) || !cx_open())
        return 20;
    for (i = 0; i < N_EVENTS; i++) {
        out[i].ie_NextEvent = i < N_EVENTS - 1 ? &out[i + 1] : NULL;
        out[i].ie_Class = IECLASS_RAWKEY;
        out[i].ie_Code = 0x20 + i;
    }
    nb.nb_Version = NB_VERSION;
    nb.nb_Name = (STRPTR)"ProbeFlush";
    nb.nb_Title = (STRPTR)"Probe flush";
    nb.nb_Descr = (STRPTR)"translated events";
    nb.nb_Unique = NBU_UNIQUE;
    nb.nb_Flags = 0;
    nb.nb_Pri = 0;
    nb.nb_Port = cxport;
    nb.nb_ReservedChannel = 0;
    broker = CxBroker(&nb, &err);
    if (!broker)
        return 20;
    filter = CxFilter((STRPTR)"rawkey ctrl lalt f6");
    AttachCxObj(filter, CxTranslate(out));
    AttachCxObj(broker, filter);
    ActivateCxObj(broker, TRUE);

    is.is_Code = (VOID (*)())handler;
    is.is_Node.ln_Pri = 51;             /* behind commodities, before Intuition */
    is.is_Node.ln_Name = (char *)"probe handler";
    io->io_Command = IND_ADDHANDLER;
    io->io_Data = &is;
    DoIO((struct IORequest *)io);

    ev.ie_Class = IECLASS_RAWKEY;
    ev.ie_Code = 0x55;                  /* F6 */
    ev.ie_Qualifier = IEQUALIFIER_CONTROL | IEQUALIFIER_LALT;
    wio->io_Command = IND_WRITEEVENT;
    wio->io_Data = &ev;
    wio->io_Length = sizeof(ev);
    SendIO((struct IORequest *)wio);
    for (i = 0; i < 100 && !g_held; i++)
        Delay(1);
    P_BOOL("the handler has the event", g_held);
    if (g_held) {
        g_broker = broker;
        start_task("flusher", flusher, 0);
        Delay(25);                      /* as far as the flusher gets */
        g_go = 1;
        Signal(g_input, SIGBREAKF_CTRL_E);
    }
    WaitIO((struct IORequest *)wio);
    for (i = 0; i < 100 && g_held && !g_flushed; i++)
        Delay(1);
    P_BOOL("the broker is gone and the library closed", g_flushed);
    P_LONG("events", g_seen);
    for (i = 0; i < g_seen; i++) {
        probe_s("class ");
        probe_hex(g_after[i].cls, 2);
        P_HEX(" code", g_after[i].code);
    }
    Delay(25);                          /* input.device has moved on */
    {
        APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

        if (p)
            FreeMem(p, 0x7ffffff0);
        Forbid();
        P_BOOL("commodities in memory after a failed allocation",
               FindName(&SysBase->LibList, (STRPTR)"commodities.library") != NULL);
        Permit();
    }
    io->io_Command = IND_REMHANDLER;
    io->io_Data = &is;
    DoIO((struct IORequest *)io);
    CloseDevice((struct IORequest *)wio);
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)wio);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(ioport);
    DeleteMsgPort(wport);
    DeleteMsgPort(cxport);
    return 0;
}
