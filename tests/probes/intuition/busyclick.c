/*
 * Probe (Phase 281): the user clicks a gadget while the program is busy and
 * does not look at its messages (KickPascal's requester fills its list).
 * Which messages wait when it is done?  The program waits busily (its task is
 * never ready to wait) or in Delay(); a click is a press and a release, both
 * while it is busy, or the release after that.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <inline/dos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Window *w;
static struct Gadget gad = { NULL, 20, 30, 60, 14, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_BOOLGADGET };
static struct Gadget added = { NULL, 20, 50, 60, 14, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_BOOLGADGET };
static volatile WORD go, done;
static WORD cx, cy;

/* another process is the user */
static void user(void)
{
    struct IOStdReq *inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    static struct InputEvent ie;
    static struct IEPointerPixel pp;
    WORD k;

    OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0);
    for (;;) {
        while (!go)
            Delay(1);
        if (go < 0)
            break;
        go = 0;
        Delay(5);
        for (k = 0; k < 3; k++) {
            memset(&ie, 0, sizeof(ie));
            if (k == 0) {
                pp.iepp_Screen = w->WScreen;
                pp.iepp_Position.X = cx;
                pp.iepp_Position.Y = cy;
                ie.ie_Class = IECLASS_NEWPOINTERPOS;
                ie.ie_SubClass = IESUBCLASS_PIXEL;
                ie.ie_Code = IECODE_NOBUTTON;
                ie.ie_EventAddress = (APTR)&pp;
            } else {
                ie.ie_Class = IECLASS_RAWMOUSE;
                ie.ie_Code = k == 1 ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX;
                ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | (k == 1 ? IEQUALIFIER_LEFTBUTTON : 0);
            }
            inp->io_Command = IND_WRITEEVENT;
            inp->io_Data = (APTR)&ie;
            inp->io_Length = sizeof(ie);
            DoIO((struct IORequest *)inp);
            Delay(3);
        }
        done = 1;
    }
    CloseDevice((struct IORequest *)inp);
    Forbid();
    go = 0;
}

static void messages(const char *label)
{
    struct IntuiMessage *m;

    probe_s(label);
    probe_ch(':');
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_s(m->Class == IDCMP_GADGETDOWN ? " down" : m->Class == IDCMP_GADGETUP ? " up" :
                m->Class == IDCMP_MOUSEBUTTONS ? " button" : m->Class == IDCMP_MOUSEMOVE ? " move" : " other");
        if (m->Class & (IDCMP_GADGETDOWN | IDCMP_GADGETUP))
            probe_s(m->IAddress == (APTR)&gad ? "1" : "2");
        ReplyMsg((struct Message *)m);
    }
    ps_kv("selected", (gad.Flags & GFLG_SELECTED) != 0);
    probe_ch('\n');
}

/* how the program spends the time while the user clicks */
static void busy(WORD how)
{
    struct RastPort *rp = w->RPort;

    done = 0;
    go = 1;
    while (!done) {
        switch (how) {
            case 0:                             /* computes */
                break;
            case 1:                             /* draws */
                Move(rp, 100, 60);
                Text(rp, (STRPTR)"TextTextText", 12);
                break;
            case 2:                             /* waits for something else */
                Delay(1);
                break;
        }
    }
}

int main(void)
{
    static const char *const name[] = { "computes", "draws", "waits" };
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 90, WA_Title, (ULONG)"B",
                       WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS,
                       WA_Gadgets, (ULONG)&gad, TAG_END);
    if (!w)
        return 20;
    SetTaskPri(FindTask(NULL), 0);
    CreateNewProcTags(NP_Entry, (ULONG)user, NP_Name, (ULONG)"user", NP_Priority, 5, NP_StackSize, 8192, TAG_DONE);
    Delay(20);
    cx = w->LeftEdge + 40;
    cy = w->TopEdge + 36;
    for (i = 0; i < 3; i++) {
        busy(i);
        messages(name[i]);
    }
    /* a gadget that is added only after the click */
    cy = w->TopEdge + 56;
    busy(0);
    AddGList(w, &added, -1, 1, NULL);
    RefreshGList(&added, w, NULL, 1);
    Delay(5);
    messages("clicked before it was added");
    busy(0);
    messages("clicked afterwards");
    /* a move ahead of the click: KickPascal's requester throws away everything
     * that waits behind a message it does not know */
    ModifyIDCMP(w, w->IDCMPFlags | IDCMP_MOUSEMOVE);
    cx += 5;
    busy(0);
    messages("IDCMP_MOUSEMOVE");
    ReportMouse(TRUE, w);
    cx -= 5;
    busy(0);
    messages("and WFLG_REPORTMOUSE");
    go = -1;
    while (go)
        Delay(2);
    CloseWindow(w);
    return 0;
}
