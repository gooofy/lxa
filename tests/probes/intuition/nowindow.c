/*
 * Probe (Task S12b): the user clicked where no window is, so no window is active.
 * Who hears of keys, menu shortcuts, the menu button, moves and ticks then,
 * with the pointer over nothing and over a window?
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
    ie.ie_Qualifier = class == IECLASS_RAWMOUSE ? IEQUALIFIER_RELATIVEMOUSE : class == IECLASS_RAWKEY ? x : 0;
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
                probe_s(m->Class == IDCMP_ACTIVEWINDOW ? " active" : m->Class == IDCMP_INACTIVEWINDOW ? " inactive" :
                        m->Class == IDCMP_RAWKEY ? " key" : m->Class == IDCMP_MENUPICK ? " menu" :
                        m->Class == IDCMP_MOUSEMOVE ? " move" : m->Class == IDCMP_INTUITICKS ? " tick" : " other");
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

static struct IntuiText text = {0, 1, JAM2, 0, 1, NULL, (UBYTE *)"Quit", NULL};
static struct MenuItem item = {NULL, 0, 0, 100, 10, ITEMTEXT | COMMSEQ | ITEMENABLED | HIGHCOMP, 0, (APTR)&text, NULL, 'Q', NULL, 0};
static struct Menu menu = {NULL, 0, 0, 80, 10, MENUENABLED, (BYTE *)"Project", &item};

static struct Window *open(const char *id, WORD x, WORD y)
{
    struct Window *win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, x, WA_Top, y,
        WA_Width, 200, WA_Height, 80, WA_Flags, WFLG_DEPTHGADGET | WFLG_DRAGBAR | WFLG_REPORTMOUSE,
        WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW | IDCMP_RAWKEY |
                  IDCMP_MENUPICK | IDCMP_MOUSEMOVE, TAG_DONE);

    if (win) {
        win->UserData = (BYTE *)id;
        SetMenuStrip(win, &menu);
    }
    return win;
}

static void all(const char *label)
{
    show(label);
    heard("  before");
    event(IECLASS_RAWKEY, 0x20, 0, 0);
    event(IECLASS_RAWKEY, 0xa0, 0, 0);
    heard("  key");
    event(IECLASS_RAWKEY, 0x10, IEQUALIFIER_RCOMMAND, 0);
    event(IECLASS_RAWKEY, 0x90, IEQUALIFIER_RCOMMAND, 0);
    heard("  shortcut");
    event(IECLASS_RAWMOUSE, IECODE_RBUTTON, 0, 0);
    event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, 0, 0);
    heard("  menu button");
}

int main(void)
{
    struct Window *a, *b;
    struct MsgPort *port;

    IntuitionBase = OpenLibrary("intuition.library", 39);
    port = CreateMsgPort();
    inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*inp));
    OpenDevice("input.device", 0, (struct IORequest *)inp, 0);
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_Title, (ULONG)"Keys", TAG_DONE);
    a = open("A", 20, 40);
    b = open("B", 300, 100);
    ActivateWindow(a);
    Delay(10);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 5, 240);
    all("A active");
    click(5, 240);
    all("clicked on nothing");
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 100, 90);
    all("pointer over A");
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 400, 150);
    all("pointer over B");
    ActivateWindow(b);
    Delay(5);
    all("B active");
    CloseWindow(b);
    Delay(5);
    all("B closed");
    ClearMenuStrip(a);
    CloseWindow(a);
    CloseScreen(scr);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(port);
    CloseLibrary(IntuitionBase);
    return 0;
}
