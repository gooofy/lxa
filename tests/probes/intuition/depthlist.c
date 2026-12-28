/*
 * Probe (Task S12b): the order of Screen.FirstWindow and the windows' depth are
 * two things.  Which window a click goes to, with a backdrop window and after
 * depth changes, and what the depth gadget does to a window that is not in
 * front but not covered either.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/layers.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct Screen *scr;
static struct IOStdReq *inp;

static void event(UBYTE class, UWORD code, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = class == IECLASS_RAWMOUSE ? IEQUALIFIER_RELATIVEMOUSE : 0;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = scr;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    Delay(5);
}

static void click(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, x, y);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0, 0);
    Delay(5);
}

/* what the windows were told of the buttons */
static void heard(const char *label)
{
    struct IntuiMessage *m;
    struct Window *w;

    probe_s(label);
    probe_s(": heard");
    for (w = scr->FirstWindow; w; w = w->NextWindow)
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            probe_ch(' ');
            probe_s((const char *)w->UserData);
            if (m->Class == IDCMP_MOUSEBUTTONS) {
                ps_kv("code", m->Code);
                ps_kv("x", m->MouseX);
                ps_kv("y", m->MouseY);
            } else
                probe_s(m->Class == IDCMP_ACTIVEWINDOW ? " active" : " inactive");
            ReplyMsg((struct Message *)m);
        }
    probe_ch('\n');
}

static void name(struct Window *w)
{
    probe_s(w ? (const char *)w->UserData : "-");
}

static void show(const char *label)
{
    struct Window *w;
    struct Layer *l;

    probe_s(label);
    probe_s(": list");
    for (w = scr->FirstWindow; w; w = w->NextWindow) {
        probe_ch(' ');
        name(w);
    }
    probe_s("  depth");
    for (l = scr->LayerInfo.top_layer; l; l = l->back)
        if (l->Window) {
            probe_ch(' ');
            name((struct Window *)l->Window);
        }
    probe_s("  active ");
    name(((struct IntuitionBase *)IntuitionBase)->ActiveWindow);
    probe_s("  title ");
    probe_s((const char *)scr->Title);
    probe_ch('\n');
}

static struct Window *open(const char *id, WORD x, WORD y, WORD w, WORD h, ULONG flags)
{
    struct Window *win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, x, WA_Top, y,
                                        WA_Width, w, WA_Height, h, WA_Flags, flags,
                                        WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW,
                                        WA_ScreenTitle, (ULONG)id, TAG_DONE);
    if (win)
        win->UserData = (BYTE *)id;
    show(id);
    return win;
}

int main(void)
{
    struct Window *a, *b, *c, *d, *e;
    struct MsgPort *port;
    ULONG f = WFLG_DEPTHGADGET | WFLG_DRAGBAR | WFLG_SMART_REFRESH;

    IntuitionBase = OpenLibrary("intuition.library", 39);
    port = CreateMsgPort();
    inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*inp));
    OpenDevice("input.device", 0, (struct IORequest *)inp, 0);
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_Title, (ULONG)"Depth", TAG_DONE);

    probe_s("## opened\n");
    a = open("A", 20, 40, 200, 80, f);
    b = open("B", 120, 80, 200, 80, f);
    d = open("D", 0, 0, 640, 256, WFLG_BACKDROP | WFLG_BORDERLESS);
    c = open("C", 400, 40, 200, 80, f);
    e = open("E", 400, 140, 200, 80, f | WFLG_ACTIVATE);
    Delay(10);
    show("all");

    click(300, 4); show("screen bar"); heard("screen bar");
    ActivateWindow(e); Delay(10); show("E active");

    probe_s("## depth by program\n");
    WindowToBack(c); Delay(5); show("C back");
    WindowToBack(a); Delay(5); show("A back");
    WindowToFront(a); Delay(5); show("A front");
    MoveWindowInFrontOf(c, b); Delay(5); show("C before B");
    MoveWindowInFrontOf(e, a); Delay(5); show("E before A");
    WindowToBack(d); Delay(5); show("D back");
    WindowToFront(d); Delay(5); show("D front");
    MoveWindowInFrontOf(d, a); Delay(5); show("D before A");
    MoveWindowInFrontOf(a, d); Delay(5); show("A before D");
    WindowToFront(a); Delay(5); show("A front");

    probe_s("## who gets the click\n");
    click(600, 230); show("on D");
    click(410, 80); show("on C");
    click(30, 70); show("on A");
    WindowToBack(c); WindowToBack(b); WindowToBack(a); Delay(5); show("A back last");
    click(150, 100); show("on A and B");
    click(410, 80); show("on C");
    click(300, 150); show("on B");
    click(5, 240); show("on D");

    probe_s("## depth gadget\n");
    WindowToFront(a); WindowToFront(b); WindowToFront(c); WindowToFront(e); Delay(5); show("start");
    click(590, 45); show("C uncovered, not in front");
    click(590, 45); show("C again");
    click(210, 45); show("A covered elsewhere");
    click(210, 45); show("A again");
    click(590, 145); show("E");

    CloseWindow(d); show("D closed");
    heard("before");
    click(5, 240); show("empty screen"); heard("empty screen");
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 30, 70);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 5, 240);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0, 0);
    show("released elsewhere"); heard("released elsewhere");
    CloseWindow(b); show("B closed");
    CloseWindow(e); show("E closed");
    b = open("B", 120, 80, 200, 80, f);
    CloseWindow(a); CloseWindow(b); CloseWindow(c);
    CloseScreen(scr);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(port);
    CloseLibrary(IntuitionBase);
    return 0;
}
