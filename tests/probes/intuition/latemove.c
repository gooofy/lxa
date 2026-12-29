/*
 * Probe (Task S12f): a program that wants to hear of the pointer's moves only
 * after they have happened.  AmigaWriter is busy with its tool bar when the
 * user drags over the text, and calls ReportMouse() and ModifyIDCMP() then.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct Window *w;
static struct IOStdReq *inp;

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = w->WScreen;
        pp.iepp_Position.X = w->LeftEdge + x;
        pp.iepp_Position.Y = w->TopEdge + y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    Delay(2);
}

static void go(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, down ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX,
          down ? IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON : IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}

/* the messages; ticks once, and only where one is certain */
static void heard(const char *what)
{
    struct IntuiMessage *m;
    WORD tx = -1;

    probe_s("  ");
    probe_s(what);
    probe_ch(':');
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class != IDCMP_INTUITICKS || (m->MouseX != tx && strstr(what, "later"))) {
            probe_s(m->Class == IDCMP_MOUSEBUTTONS ? " button" : m->Class == IDCMP_MOUSEMOVE ? " move" : m->Class == IDCMP_RAWKEY ? " key" :
                    m->Class == IDCMP_INTUITICKS ? " tick" : " other");
            probe_ch('(');
            ps_kv("x", m->MouseX);
            ps_kv("y", m->MouseY);
            probe_ch(')');
        }
        if (m->Class == IDCMP_INTUITICKS)
            tx = m->MouseX;
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
}

#define REPORT  1       /* ReportMouse(TRUE) late */
#define IDCMP   2       /* ModifyIDCMP(+MOUSEMOVE) late */
#define PRESS   4
#define STILL   8       /* no move after the press */
#define BACK    16      /* moved and back to the place of the press */

static void one(const char *label, WORD how, ULONG more)
{
    ULONG idcmp = IDCMP_MOUSEBUTTONS | more;

    probe_s(label);
    probe_ch('\n');
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 20, WA_Width, 240, WA_Height, 100, WA_Title, (ULONG)"M",
                       WA_Activate, TRUE, WA_ReportMouse, !(how & REPORT),
                       WA_IDCMP, how & IDCMP ? idcmp : idcmp | IDCMP_MOUSEMOVE, TAG_END);
    if (!w)
        return;
    Delay(10);
    go(60, 60);
    if (how & PRESS)
        button(TRUE);
    if (!(how & STILL)) {
        go(100, 62);
        go(140, 64);
    }
    if (how & BACK)
        go(60, 60);
    heard("before");
    if (how & REPORT)
        ReportMouse(TRUE, w);
    if (how & IDCMP)
        ModifyIDCMP(w, idcmp | IDCMP_MOUSEMOVE);
    heard("at once");
    Delay(20);
    heard("later");
    Delay(20);
    heard("and later");
    if (how & PRESS)
        button(FALSE);
    heard("released");
    go(150, 66);
    heard("moved");
    CloseWindow(w);
    w = NULL;
}

/* which event brings the move: script characters r (ReportMouse(TRUE)), o
 * (ReportMouse(FALSE)), p (press), u (release), m (move), b (back to where
 * it was), k (a key), R (the right button) */
static void script(const char *what, BOOL report)
{
    WORD x = 60;

    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 20, WA_Width, 240, WA_Height, 100, WA_Title, (ULONG)"M",
                       WA_Activate, TRUE, WA_ReportMouse, report, WA_RMBTrap, TRUE,
                       WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY, TAG_END);
    if (!w)
        return;
    probe_s(report ? "on, " : "off, ");
    probe_s(what);
    probe_ch('\n');
    Delay(10);
    go(60, 60);
    heard("start");
    for (; *what; what++) {
        char t[2] = { *what, 0 };

        switch (*what) {
        case 'r': ReportMouse(TRUE, w); Delay(2); break;
        case 'o': ReportMouse(FALSE, w); Delay(2); break;
        case 'p': button(TRUE); break;
        case 'u': button(FALSE); break;
        case 'm': go(x += 10, 60); break;
        case 'b': go(60, 60); break;
        case 'k': event(IECLASS_RAWKEY, 0x45, 0, 0, 0); event(IECLASS_RAWKEY, 0xc5, 0, 0, 0); break;
        case 'R': event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
                  event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0); break;
        }
        heard(t);
    }
    CloseWindow(w);
    w = NULL;
}

int main(void)
{
    struct MsgPort *mp = CreateMsgPort();

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(mp, sizeof(struct IOStdReq));
    if (!IntuitionBase || !inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    one("both late", REPORT | IDCMP | PRESS, 0);
    one("both late, ticks", REPORT | IDCMP | PRESS, IDCMP_INTUITICKS);
    one("ReportMouse() late", REPORT | PRESS, 0);
    one("ModifyIDCMP() late", IDCMP | PRESS, 0);
    one("both late, no move", REPORT | IDCMP | PRESS | STILL, 0);
    one("both late, and back", REPORT | IDCMP | PRESS | BACK, 0);
    one("both late, no button", REPORT | IDCMP, 0);
    one("both late, no button, ticks", REPORT | IDCMP, IDCMP_INTUITICKS);
    script("rpu", FALSE);
    script("rkpu", FALSE);
    script("rRpu", FALSE);
    script("prkuu", FALSE);
    script("prmu", FALSE);
    script("prouru", FALSE);
    script("pru", TRUE);
    script("poru", TRUE);
    script("mrpmu", FALSE);
    script("pmrupu", FALSE);
    script("ombrpu", TRUE);
    script("omrpu", TRUE);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(mp);
    CloseLibrary(IntuitionBase);
    return 0;
}
