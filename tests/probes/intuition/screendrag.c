/*
 * Probe (Phase 281): input on screens that do not start at the top of the
 * display and the place of a screen opened behind the others.
 *
 * The pointer is put on a pixel of a screen dragged 40 lines down
 * (IECLASS_NEWPOINTERPOS) and the left button pressed there: which window
 * and gadget get it, and with which position.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_wb, *g_s;
static struct Window *g_a, *g_b;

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
    Delay(5);
}

static void messages(const char *name, struct Window *w)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
    {
        probe_s("  "); probe_s(name);
        probe_s(m->Class == IDCMP_GADGETDOWN ? " gadget" : " button ");
        if (m->Class == IDCMP_MOUSEBUTTONS)
            probe_hex(m->Code, 2);
        probe_s(" at "); probe_dec(m->MouseX);
        probe_ch(','); probe_dec(m->MouseY);
        probe_ch('\n');
        ReplyMsg((struct Message *)m);
    }
}

static void click(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    probe_s("click "); probe_dec(x); probe_ch(','); probe_dec(y); probe_ch('\n');
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE, NULL);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    messages("A", g_a);
    messages("B", g_b);
    probe_s("  screen "); probe_dec(g_s->MouseX); probe_ch(','); probe_dec(g_s->MouseY);
    probe_ch('\n');
}

static void order(const char *label)
{
    struct Screen *s;

    probe_s(label);
    probe_ch(':');
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        probe_s(s == g_wb ? " workbench" : s == g_s ? " custom" : " other");
    probe_ch('\n');
}

static struct Gadget g_gad = {NULL, 20, 30, 40, 20, GFLG_GADGHCOMP, GACT_IMMEDIATE, GTYP_BOOLGADGET};

int main(void)
{
    struct MsgPort *port = CreateMsgPort();

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !g_ireq || OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_wb = LockPubScreen(NULL);

    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Behind, TRUE, TAG_END);
    order("opened behind");
    ScreenToFront(g_s);
    order("to front");
    ScreenToBack(g_s);
    order("to back");
    CloseScreen(g_s);

    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "drag", TAG_END);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 20, WA_Width, 100, WA_Height, 80,
                         WA_Borderless, TRUE, WA_Activate, TRUE, WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_GADGETDOWN,
                         WA_Gadgets, &g_gad, TAG_END);
    g_b = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 100, WA_Width, 100, WA_Height, 80,
                         WA_Borderless, TRUE, WA_IDCMP, IDCMP_MOUSEBUTTONS, TAG_END);
    Delay(10);
    messages("A", g_a);
    messages("B", g_b);
    click(5, 25);
    click(30, 60);
    MoveScreen(g_s, 0, 40);
    Delay(5);
    P_LONG("TopEdge", g_s->TopEdge);
    click(5, 25);
    click(30, 60);
    click(5, 90);
    click(5, 110);

    CloseWindow(g_b);
    CloseWindow(g_a);
    CloseScreen(g_s);
    UnlockPubScreen(NULL, g_wb);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
