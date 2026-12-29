/*
 * The last moment for the answer to IDCMP_REQVERIFY, MENUHOT and SIZEVERIFY: until
 * input.device's 31st timer event after the question, whenever between two of them it
 * was asked.  1: the answer counts.
 */
#include "verify.h"

static volatile LONG g_ticks;
static struct Interrupt g_is;

__attribute__((used)) struct InputEvent *count_c(struct InputEvent *list)
{
    struct InputEvent *ie;

    for (ie = list; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_TIMER)
            g_ticks++;
    return list;
}
extern void count(void);
__asm__("\n\t.globl _count\n_count:\n\tmove.l a0,-(sp)\n\tjsr _count_c\n\taddq.l #4,sp\n\trts\n");

static void tick(LONG n, int plus)
{
    while (g_ticks < n)
        WaitTOF();
    while (plus--)
        WaitTOF();
}

/* asked "phase" frames after an event, answered "plus" frames after the nth one */
static BOOL trial(int q, int phase, int n, int plus)
{
    ULONG class = q == 0 ? IDCMP_REQVERIFY : q == 2 ? IDCMP_MENUVERIFY : IDCMP_SIZEVERIFY;
    struct IntuiMessage *m;
    LONG t;
    BOOL ok;

    ActivateWindow(g_a);
    move(q == 4 ? g_a->LeftEdge + g_a->Width - 4 : 60, q == 4 ? g_a->TopEdge + g_a->Height - 3 : 100, 0);
    Delay(55);
    ModifyIDCMP(g_a, g_a->IDCMPFlags | class);
    if (q == 0) {
        SetDMRequest(g_a, init(&g_dm, 0));
        down();
        up();
    }
    finish_events();
    heard();
    tick(g_ticks + 1, phase);
    t = g_ticks;
    if (q == 4)
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    else
        event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
    WaitTOF();
    if (q == 0)
        up();
    while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort)) && m->Class != class)
        ReplyMsg((struct Message *)m);
    if (!m)
        printf("?");
    tick(t + n, plus);
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    ok = q == 0 ? (g_dm.Flags & REQACTIVE) != 0 : q == 2 ? menus() : !layers_free();
    if (q)
        button((q == 4 ? IECODE_LBUTTON : IECODE_RBUTTON) | IECODE_UP_PREFIX);
    else if (ok)
        EndRequest(&g_dm, g_a);
    clean();
    return ok;
}

static void limit(const char *what, int q, int phase)
{
    BOOL in, out;

    printf("%s, phase %d\n", what, phase);
    in = trial(q, phase, 30, 4);
    out = trial(q, phase, 31, 0);
    printf(" after 30 events %d, after 31 %d\n", in, out);
}

int main(void)
{
    struct IOStdReq *io;
    struct MsgPort *port;

    if (!begin())
        return 20;
    port = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0);
    g_is.is_Code = (void (*)())count;
    g_is.is_Node.ln_Pri = 60;
    io->io_Command = IND_ADDHANDLER;
    io->io_Data = &g_is;
    DoIO((struct IORequest *)io);
    limit("REQVERIFY", 0, 1);
    limit("REQVERIFY", 0, 5);
    limit("MENUHOT", 2, 1);
    limit("MENUHOT", 2, 5);
    limit("SIZEVERIFY", 4, 3);
    io->io_Command = IND_REMHANDLER;
    io->io_Data = &g_is;
    DoIO((struct IORequest *)io);
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    cleanup();
    return 0;
}
