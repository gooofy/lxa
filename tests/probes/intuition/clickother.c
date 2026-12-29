/*
 * Probe (Task S12d): what a program with several windows on one message port
 * hears of a click into one of them that is not active, message by message and
 * how many come together: a program may look at the last of them only.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
static struct Screen *s;
static struct Window *w[2];
static struct IOStdReq *inp;
static struct MsgPort *port;

#define CLASSES (IDCMP_NEWSIZE | IDCMP_MOUSEBUTTONS | IDCMP_GADGETUP | IDCMP_MENUPICK | IDCMP_ACTIVEWINDOW | \
                 IDCMP_INACTIVEWINDOW | IDCMP_CHANGEWINDOW)

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ev;
    static struct IEPointerPixel pp;

    ev.ie_NextEvent = NULL;
    ev.ie_Class = class;
    ev.ie_SubClass = 0;
    ev.ie_Code = code;
    ev.ie_Qualifier = qual;
    ev.ie_EventAddress = NULL;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = s;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ev.ie_SubClass = IESUBCLASS_PIXEL;
        ev.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ev;
    inp->io_Length = sizeof(ev);
    DoIO((struct IORequest *)inp);
}

static void told(const char *when, BOOL front)
{
    struct IntuiMessage *m;
    struct Window *last = NULL;

    probe_s(when);
    probe_ch(':');
    while ((m = (struct IntuiMessage *)GetMsg(port))) {
        probe_s(m->IDCMPWindow == w[0] ? "  A " : "  B ");
        switch (m->Class) {
            case IDCMP_ACTIVEWINDOW:   probe_s("active"); break;
            case IDCMP_INACTIVEWINDOW: probe_s("inactive"); break;
            case IDCMP_CHANGEWINDOW:   probe_s("changed "); probe_dec(m->Code); break;
            case IDCMP_NEWSIZE:        probe_s("size"); break;
            case IDCMP_MENUPICK:       probe_s("menu"); break;
            case IDCMP_MOUSEBUTTONS:   probe_s(m->Code == SELECTDOWN ? "down" : m->Code == SELECTUP ? "up" : "button"); break;
            default:                   probe_hex(m->Class, 8);
        }
        last = m->IDCMPWindow;
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
    if (front && last)
        WindowToFront(last);
}

static void click(const char *what, WORD x, WORD y, BOOL front)
{
    P_SECTION(what);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
    Delay(5);
    told("moved", FALSE);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    told("pressed", front);
    Delay(1);
    told("a frame later", front);
    Delay(5);
    told("five more", front);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    told("released", front);
    Delay(5);
    told("five frames later", front);
}

int main(void)
{
    int i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    port = CreateMsgPort();
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!IntuitionBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    for (i = 0; i < 2; i++) {
        w[i] = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, i * 200, WA_Top, 40, WA_Width, 250, WA_Height, 100,
                              WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_Activate, i == 0, WA_IDCMP, 0, TAG_END);
        if (!w[i])
            return 20;
        w[i]->UserPort = port;
        ModifyIDCMP(w[i], CLASSES);
    }
    Delay(10);
    told("opened", FALSE);
    click("B", 400, 100, FALSE);
    click("B again", 400, 100, FALSE);
    click("A, brought to the front", 20, 100, TRUE);
    click("A again, brought to the front", 20, 100, TRUE);
    click("B, brought to the front", 400, 100, TRUE);
    click("B again, brought to the front", 400, 100, TRUE);
    while (i-- > 0) {
        w[i]->UserPort = NULL;          /* it is the program's own */
        ModifyIDCMP(w[i], 0);
        CloseWindow(w[i]);
    }
    CloseScreen(s);
    CloseDevice((struct IORequest *)inp);
    CloseLibrary(IntuitionBase);
    return 0;
}
