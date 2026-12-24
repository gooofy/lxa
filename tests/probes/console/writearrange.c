/*
 * Probe (Phase 281): a task writes to its console while another moves,
 * sizes, arranges, opens and closes windows.  Both allocate memory and wait
 * for each other's layers all the time.  Afterwards both have ended, no lock
 * is held, Forbid() nesting is intact and the free memory is consistent.
 */
#include <dos/dostags.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <clib/dos_protos.h>
#include "conmap.h"
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static volatile BOOL stop, ended;
static volatile BYTE worst = -1;
static volatile LONG writes;
static ULONG seed;

static LONG rnd(LONG n)
{
    seed = seed * 1103515245UL + 12345UL;
    return (LONG)((seed >> 16) & 0x7fff) % n;
}

static void nest(void)
{
    BYTE td = SysBase->TDNestCnt;

    if (td != -1)
        worst = td;
}

static void writer(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq req = *io;

    req.io_Message.mn_ReplyPort = port;
    while (!stop) {
        req.io_Command = CMD_WRITE;
        req.io_Data = (APTR)"HEHE HEHE\nEEE";
        req.io_Length = -1;
        DoIO((struct IORequest *)&req);
        nest();
        writes++;
        Delay(1);
    }
    DeleteMsgPort(port);
    Forbid();
    ended = TRUE;
}

static struct Window *window(WORD x, WORD y)
{
    return OpenWindowTags(NULL, WA_Left, x, WA_Top, y, WA_Width, 150, WA_Height, 60,
                          WA_SimpleRefresh, TRUE, WA_MinWidth, 60, WA_MinHeight, 30,
                          WA_MaxWidth, 300, WA_MaxHeight, 150, TAG_END);
}

/* are all free chunks in order, inside their region and as large as it says? */
static BOOL memory_ok(void)
{
    struct MemHeader *mh;
    struct MemChunk *mc;
    ULONG n, last;
    BOOL ok = TRUE;

    Forbid();
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; ok && mh->mh_Node.ln_Succ;
         mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
        n = 0;
        last = (ULONG)mh->mh_Lower;
        for (mc = mh->mh_First; ok && mc; mc = mc->mc_Next) {
            ok = (ULONG)mc >= last && !((ULONG)mc & 7) &&
                 (ULONG)mc + mc->mc_Bytes <= (ULONG)mh->mh_Upper;
            last = (ULONG)mc + mc->mc_Bytes;
            n += mc->mc_Bytes;
        }
        if (n != mh->mh_Free)
            ok = FALSE;
    }
    Permit();
    return ok;
}

static void run(const char *name, ULONG start, BOOL sizes_only, int ops)
{
    struct Window *a, *b, *v, *x;
    int i;

    P_SECTION(name);
    probe_flush();
    seed = start;
    stop = ended = FALSE;
    writes = 0;
    worst = -1;
    w = window(20, 20);
    a = window(100, 50);
    b = window(180, 80);
    if (!w || !a || !b || !con_open())
        return;
    CreateNewProcTags(NP_Entry, (ULONG)writer, NP_StackSize, 16384, TAG_END);
    for (i = 0; i < ops; i++) {
        LONG k = rnd(3);

        x = k == 0 ? w : k == 1 ? a : b;
        switch (rnd(sizes_only ? 2 : 6)) {
        case 0:
            MoveWindow(x, x->LeftEdge > 200 ? -20 : 15, x->TopEdge > 100 ? -15 : 7);
            break;
        case 1:
            SizeWindow(x, rnd(40) - 20, rnd(20) - 10);
            break;
        case 2:
            WindowToFront(x);
            break;
        case 3:
            WindowToBack(x);
            break;
        case 4:
            v = window(rnd(200), rnd(100));
            Delay(rnd(3));
            if (v)
                CloseWindow(v);
            break;
        case 5:
            Delay(1);
            break;
        }
        nest();
        Delay(1);
    }
    stop = TRUE;
    for (i = 0; i < 100 && !ended; i++)
        Delay(1);
    Delay(25);      /* on 3.1 input.device still moves windows */
    P_LONG("writer ended", ended);
    P_LONG("it has written", writes > 5);
    P_LONG("TDNestCnt", worst);
    P_LONG("LayerInfo held", w->WScreen->LayerInfo.Lock.ss_NestCount);
    P_LONG("layers held", w->WLayer->Lock.ss_NestCount + a->WLayer->Lock.ss_NestCount +
           b->WLayer->Lock.ss_NestCount);
    P_LONG("free memory consistent", memory_ok());
    con_close();
    CloseWindow(b);
    CloseWindow(a);
    CloseWindow(w);
    probe_flush();
}

int main(void)
{
    if (!cm_init())
        return 20;
    run("all operations", 5, FALSE, 30);
    run("move and size", 99, TRUE, 18);
    cm_exit();
    return 0;
}
