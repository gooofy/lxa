/*
 * Probe (Task S4): messages that a program still has when the window's ports go.
 * BGUI opens a window with a port of its own, takes the messages from it, calls
 * ModifyIDCMP(0), gives the window a port that several share, and replies then.
 * The reply goes to the message's mn_ReplyPort, which stays until the window closes,
 * also while WindowPort is NULL.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase = NULL;

#define BLOCKS 64
static APTR block[BLOCKS];

/* fills what has been freed: blocks of the size of a port */
static void fill(void)
{
    int i, k;

    for (i = 0; i < BLOCKS; i++)
        if ((block[i] = AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC)))
            for (k = 0; k < (int)sizeof(struct MsgPort) / 2; k++)
                ((UWORD *)block[i])[k] = 0x0001;
}

static void unfill(void)
{
    int i;

    for (i = 0; i < BLOCKS; i++)
        if (block[i])
            FreeMem(block[i], sizeof(struct MsgPort));
}

static void look(const char *what, struct MsgPort *p)
{
    P_STR("*", what);
    P_LONG("ln_Type", p->mp_Node.ln_Type);
    P_LONG("action", p->mp_Flags & PF_ACTION);
    P_BOOL("its list is empty", p->mp_MsgList.lh_Head == (struct Node *)&p->mp_MsgList.lh_Tail &&
           p->mp_MsgList.lh_Tail == NULL && p->mp_MsgList.lh_TailPred == (struct Node *)&p->mp_MsgList.lh_Head);
}

static struct Window *open_window(void)
{
    return OpenWindowTags(NULL, WA_Left, 20, WA_Top, 40, WA_Width, 200, WA_Height, 60,
                          WA_IDCMP, IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW, WA_Activate, TRUE, TAG_END);
}

static struct Message *message(struct Window *w)
{
    WaitPort(w->UserPort);
    return GetMsg(w->UserPort);
}

int main(void)
{
    struct Window *w, *w2;
    struct Message *m, *m2;
    struct MsgPort *reply, *shared;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);

    P_SECTION("ModifyIDCMP(0)");
    w2 = OpenWindowTags(NULL, WA_Left, 240, WA_Top, 40, WA_Width, 100, WA_Height, 60, TAG_END);
    w = open_window();
    m = message(w);
    ActivateWindow(w2);                 /* and a second message */
    m2 = message(w);
    reply = m->mn_ReplyPort;
    P_BOOL("mn_ReplyPort is WindowPort", reply == w->WindowPort);
    look("before", reply);
    ModifyIDCMP(w, 0);
    P_NULL("UserPort", w->UserPort);
    P_NULL("WindowPort", w->WindowPort);
    fill();
    look("after", reply);
    ReplyMsg(m2);
    Delay(3);
    look("replied while WindowPort is NULL", reply);
    shared = CreateMsgPort();
    w->UserPort = shared;
    ModifyIDCMP(w, IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW);
    P_NULL("WindowPort", w->WindowPort);
    P_BOOL("it is the same as before", w->WindowPort == reply);
    look("with a shared port", reply);
    if (w->WindowPort == reply)
        ReplyMsg(m);
    unfill();
    w->UserPort = NULL;
    ModifyIDCMP(w, 0);
    CloseWindow(w);
    CloseWindow(w2);
    DeleteMsgPort(shared);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
