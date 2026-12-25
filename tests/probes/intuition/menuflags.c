/*
 * Probe (Phase 281): how long the drawn-state flags of the last menu session
 * (MIDRAWN, HIGHITEM) stay in the menu strip after a selection.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct Window *w, *v;
static struct IOStdReq *inp;
static struct IntuiText t1 = { 0, 1, JAM2, 1, 1, NULL, (UBYTE *)"First", NULL };
static struct IntuiText t2 = { 0, 1, JAM2, 1, 1, NULL, (UBYTE *)"Second", NULL };
static struct MenuItem i2 = { NULL, 0, 10, 80, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, (APTR)&t2 };
static struct MenuItem i1 = { &i2, 0, 0, 80, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, (APTR)&t1 };
static struct Menu menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &i1 };

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    ie.ie_X = x;
    ie.ie_Y = y;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    Delay(4);
}

static void go(WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    pp.iepp_Screen = w->WScreen;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    ie.ie_Class = IECLASS_NEWPOINTERPOS;
    ie.ie_SubClass = IESUBCLASS_PIXEL;
    ie.ie_Code = IECODE_NOBUTTON;
    ie.ie_EventAddress = (APTR)&pp;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    Delay(4);
}

static void press(UWORD code, UWORD qual)
{
    event(IECLASS_RAWMOUSE, code, qual | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}

static void state(const char *label)
{
    struct IntuiMessage *m;
    WORD picks = 0;

    Delay(4);
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class == IDCMP_MENUPICK)
            picks++;
        ReplyMsg((struct Message *)m);
    }
    probe_s(label);
    probe_s(": menu ");
    probe_hex(menu.Flags, 4);
    probe_s(" items ");
    probe_hex(i1.Flags, 4);
    probe_ch(' ');
    probe_hex(i2.Flags, 4);
    ps_kv("picks", picks);
    ps_kv("x", w->WScreen->MouseX);
    ps_kv("y", w->WScreen->MouseY);
    probe_ch('\n');
}

static void pick(void)
{
    go(20, 4);
    press(IECODE_RBUTTON, IEQUALIFIER_RBUTTON);
    go(20, 26);
    go(22, 26);
    press(IECODE_RBUTTON | IECODE_UP_PREFIX, 0);
    state("Second picked");
}

static void click(WORD x, WORD y)
{
    go(x, y);
    press(IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON);
    press(IECODE_LBUTTON | IECODE_UP_PREFIX, 0);
}

static struct Window *second(BOOL active)
{
    return OpenWindowTags(NULL, WA_Left, 300, WA_Top, 100, WA_Width, 100, WA_Height, 50,
                          WA_Title, (ULONG)"V", WA_Activate, active, TAG_END);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 60, WA_Width, 200, WA_Height, 100, WA_Title, (ULONG)"W",
                       WA_Activate, TRUE, WA_IDCMP, IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY, TAG_END);
    if (!w)
        return 20;
    Delay(10);
    SetMenuStrip(w, &menu);
    state("set");
    pick();
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
    state("a key");
    go(100, 120);
    state("the pointer moved");
    click(100, 120);
    state("a click in the window");
    pick();
    v = second(FALSE);
    state("a window opened, not active");
    ActivateWindow(v);
    state("it was activated");
    ActivateWindow(w);
    state("the first one again");
    pick();
    ActivateWindow(w);
    state("activated while active");
    CloseWindow(v);
    state("the other window closed");
    v = second(TRUE);
    state("a window opened, active");
    CloseWindow(v);
    state("closed");
    pick();
    click(500, 180);
    state("a click outside of all windows");
    ActivateWindow(w);
    state("active again");
    pick();
    MoveWindow(w, 10, 0);
    state("moved");
    ResetMenuStrip(w, &menu);
    state("ResetMenuStrip");
    pick();
    ClearMenuStrip(w);
    state("ClearMenuStrip");
    SetMenuStrip(w, &menu);
    state("SetMenuStrip");
    ClearMenuStrip(w);
    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
