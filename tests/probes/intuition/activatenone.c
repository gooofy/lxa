/*
 * Probe (Task F1): ActivateWindow() with what is no open window: NULL, a window that
 * is closed, memory that never was one.  Art Department Professional activates the
 * first window of its operator's screen, which the operator may just have closed.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase = NULL;

static struct Window *open(WORD left)
{
    return OpenWindowTags(NULL, WA_Left, left, WA_Top, 30, WA_Width, 160, WA_Height, 60,
                          WA_Title, (ULONG)"Activate none", WA_DragBar, TRUE, WA_Activate, FALSE,
                          WA_IDCMP, IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW, TAG_END);
}

static void state(const char *label, struct Window *w)
{
    struct IntuiMessage *m;

    Delay(10);
    probe_s(label);
    probe_s(w->Flags & WFLG_WINDOWACTIVE ? ": active" : ": not active");
    probe_s(IntuitionBase->ActiveWindow == w ? ", ActiveWindow" :
            IntuitionBase->ActiveWindow ? ", another is ActiveWindow" : ", ActiveWindow is NULL");
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
    {
        probe_s(m->Class == IDCMP_ACTIVEWINDOW ? ", told ACTIVE" : ", told INACTIVE");
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
}

int main(void)
{
    struct Window *a, *b, *closed, *never;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    a = open(10);
    b = open(200);
    closed = open(390);
    never = (struct Window *)AllocVec(sizeof(struct Window) + 64, MEMF_PUBLIC | MEMF_CLEAR);
    if (!a || !b || !closed || !never)
        return 20;
    CloseWindow(closed);

    ActivateWindow(a);
    state("a", a);
    ActivateWindow(NULL);
    state("NULL", a);
    ActivateWindow(closed);
    state("closed", a);
    ActivateWindow(never);
    state("never one", a);
    ActivateWindow(b);
    state("b", b);
    state("a", a);
    ActivateWindow(NULL);
    ActivateWindow(a);
    state("NULL, then a", a);
    state("b", b);
    ActivateWindow(b);
    ActivateWindow(NULL);
    state("b, then NULL", b);
    state("a", a);

    CloseWindow(b);
    CloseWindow(a);
    FreeVec(never);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
