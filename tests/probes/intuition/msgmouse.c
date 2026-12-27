/*
 * Probe: where the pointer is, in the messages that are not about it and in
 * the window when they have been sent.
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_s;

static void event(UBYTE class, UBYTE subclass, UWORD code, UWORD qualifier, APTR address)
{
    struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_SubClass = subclass;
    ie.ie_Code = code;
    ie.ie_Qualifier = qualifier;
    ie.ie_EventAddress = address;
    g_ireq->io_Command = IND_WRITEEVENT;
    g_ireq->io_Data = (APTR)&ie;
    g_ireq->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_ireq);
    Delay(3);
}

static void point(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

static void messages(const char *label, struct Window *w)
{
    struct IntuiMessage *m;

    Delay(10);
    probe_s(label);
    probe_s(": window ");
    probe_dec(w->MouseX);
    probe_ch(' ');
    probe_dec(w->MouseY);
    probe_ch('\n');
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_s("  ");
        switch (m->Class) {
        case IDCMP_ACTIVEWINDOW: probe_s("ACTIVEWINDOW"); break;
        case IDCMP_INACTIVEWINDOW: probe_s("INACTIVEWINDOW"); break;
        case IDCMP_NEWSIZE: probe_s("NEWSIZE"); break;
        case IDCMP_CHANGEWINDOW: probe_s("CHANGEWINDOW"); break;
        case IDCMP_REFRESHWINDOW: probe_s("REFRESHWINDOW"); break;
        case IDCMP_MOUSEMOVE: probe_s("MOUSEMOVE"); break;
        case IDCMP_RAWKEY: probe_s("RAWKEY"); break;
        case IDCMP_MOUSEBUTTONS: probe_s("MOUSEBUTTONS"); break;
        default: probe_hex(m->Class, 8);
        }
        probe_ch(' ');
        probe_dec(m->MouseX);
        probe_ch(' ');
        probe_dec(m->MouseY);
        probe_ch('\n');
        ReplyMsg((struct Message *)m);
    }
}

int main(void)
{
    struct MsgPort *port;
    struct Window *a, *b;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    port = CreateMsgPort();
    g_ireq = (struct IOStdReq *)CreateIORequest(port, sizeof(*g_ireq));
    if (!IntuitionBase || !g_ireq || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_ireq, 0))
        return 0;
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    if (!g_s)
        return 0;
    point(300, 100);
    a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 30, WA_Width, 200, WA_Height, 60,
                       WA_Activate, TRUE, WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_MaxWidth, -1, WA_MaxHeight, -1,
                       WA_IDCMP, IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW | IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW |
                       IDCMP_REFRESHWINDOW | IDCMP_MOUSEMOVE | IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS, TAG_END);
    b = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 250, WA_Top, 50, WA_Width, 100, WA_Height, 60,
                       WA_DragBar, TRUE, WA_IDCMP, IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW, TAG_END);
    if (!a || !b)
        return 0;
    messages("A opened", a);
    ActivateWindow(b);
    messages("A, B activated", a);
    messages("B, B activated", b);
    ActivateWindow(a);
    messages("A, A activated", a);
    messages("B, A activated", b);
    ActivateWindow(a);
    messages("A, activated once more", a);
    MoveWindow(a, 10, 5);
    messages("A moved", a);
    SizeWindow(a, 10, 5);
    messages("A sized", a);
    ChangeWindowBox(a, 5, 40, 180, 50);
    messages("A changed", a);
    a->Flags |= WFLG_REPORTMOUSE;
    ModifyIDCMP(a, a->IDCMPFlags | IDCMP_DELTAMOVE);
    point(310, 104);
    messages("A, delta", a);
    ActivateWindow(b);
    ActivateWindow(a);
    messages("A, delta, activated", a);
    CloseWindow(b);
    CloseWindow(a);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_ireq);
    DeleteIORequest((struct IORequest *)g_ireq);
    DeleteMsgPort(port);
    CloseLibrary(IntuitionBase);
    return 0;
}
