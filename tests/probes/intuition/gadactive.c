/*
 * Probe (Phase 281): another window is activated, or the active one closed,
 * while a gadget is active: a string gadget ends, a held gadget is finished
 * first (ActivateWindow() is put off, CloseWindow() waits for the release).
 * A click elsewhere ends the string gadget.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <dos/dostags.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct Window *w, *b;
static struct IOStdReq *inp;
static struct PropInfo pi = { FREEHORIZ | AUTOKNOB, 0x8000, 0, 0x2000, 0xffff };
static struct Image im;
static struct Gadget g[3];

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
    Delay(4);
}

static void go(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void heard(const char *who, struct Window *win)
{
    struct IntuiMessage *m;

    if (!win)
        return;
    probe_ch(' ');
    probe_s(who);
    probe_ch(':');
    while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
        probe_ch(' ');
        probe_s(m->Class == IDCMP_GADGETDOWN ? "down" : m->Class == IDCMP_GADGETUP ? "up" :
                m->Class == IDCMP_MOUSEBUTTONS ? "button" : m->Class == IDCMP_MOUSEMOVE ? "move" :
                m->Class == IDCMP_ACTIVEWINDOW ? "active" : m->Class == IDCMP_INACTIVEWINDOW ? "inactive" :
                m->Class == IDCMP_MENUPICK ? "menu" : "other");
        if (m->Class == IDCMP_MOUSEBUTTONS) {
            probe_ch('(');
            probe_hex(m->Code, 2);
            ps_kv("x", m->MouseX);
            ps_kv("y", m->MouseY);
            probe_ch(')');
        }
        ReplyMsg((struct Message *)m);
    }
}

static void both(const char *label)
{
    probe_s(label);
    heard("A", w);
    heard("B", b);
    probe_ch('\n');
}

static void press(UWORD code, BOOL on)
{
    event(IECLASS_RAWMOUSE, on ? code : code | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE | (!on ? 0 : code == IECODE_LBUTTON ? IEQUALIFIER_LEFTBUTTON :
                                       code == IECODE_RBUTTON ? IEQUALIFIER_RBUTTON : IEQUALIFIER_MIDBUTTON), 0, 0);
}

static void down(void)
{
    press(IECODE_LBUTTON, TRUE);
}

static void up(void)
{
    press(IECODE_LBUTTON, FALSE);
}

#define IDC IDCMP_GADGETDOWN | IDCMP_MENUPICK | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW
static UBYTE buf[20] = "abc", undo[20];
static struct StringInfo si = { buf, undo, 0, 20 };

static struct Window *openA(void)
{
    WORD i;

    memset(g, 0, sizeof(g));
    for (i = 0; i < 3; i++) {
        g[i].NextGadget = i < 2 ? &g[i + 1] : NULL;
        g[i].LeftEdge = 20;
        g[i].TopEdge = 20 + i * 20;
        g[i].Width = 100;
        g[i].Height = 12;
        g[i].Activation = GACT_IMMEDIATE | GACT_RELVERIFY;
        g[i].GadgetType = i == 0 ? GTYP_STRGADGET : i == 1 ? GTYP_BOOLGADGET : GTYP_PROPGADGET;
    }
    g[0].SpecialInfo = &si;
    g[2].SpecialInfo = &pi;
    g[2].GadgetRender = &im;
    pi.HorizPot = 0x8000;
    strcpy((char *)buf, "abcdef");
    return OpenWindowTags(NULL, WA_Left, 50, WA_Top, 12, WA_Width, 240, WA_Height, 99, WA_Title, (ULONG)"A", WA_Activate, TRUE, WA_DragBar, TRUE,
        WA_Gadgets, (ULONG)g, WA_ReportMouse, TRUE, WA_IDCMP, IDC, TAG_END);
}

static struct Window *openB(BOOL act)
{
    return OpenWindowTags(NULL, WA_Left, 50, WA_Top, 120, WA_Width, 240, WA_Height, 80, WA_Title, (ULONG)"B", WA_Activate, act,
        WA_ReportMouse, TRUE, WA_IDCMP, IDC, TAG_END);
}

static void done(void)
{
    if (w)
        CloseWindow(w);
    if (b)
        CloseWindow(b);
    w = b = NULL;
    Delay(10);
}

static struct Window *closing;
static volatile WORD closed;

/* CloseWindow() may wait for the button: not in the process that releases it */
static void closer(void)
{
    CloseWindow(closing);
    closed = 1;
}

static void click(const char *label, WORD x, WORD y)
{
    go(x, y);
    down();
    up();
    both(label);
}

int main(void)
{
    static const char *held[] = { "nothing held, B activated", "bool held, B activated", "knob held, B activated" };
    WORD t;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;

    for (t = 0; t < 3; t++) {
        P_SECTION(t == 0 ? "string active, B opens active" : t == 1 ? "string active, ActivateWindow(B)" :
                           "string active, click beside it");
        w = openA();
        b = t ? openB(FALSE) : NULL;
        Delay(20);
        click("click string", 40, 26);
        if (t == 0)
            b = openB(TRUE);
        else if (t == 1)
            ActivateWindow(b);
        else
            click("click beside", 200, 50);
        Delay(20);
        both(t < 2 ? "B activated" : "then");
        go(60, 140);
        both("move over B");
        down();
        both("press B");
        up();
        both("release B");
        go(70, 152);
        both("move over B");
        ps_kv("string gadget selected", (g[0].Flags & GFLG_SELECTED) != 0);
        probe_ch('\n');
        done();
    }

    for (t = 0; t < 3; t++) {
        P_SECTION(held[t]);
        w = openA();
        b = openB(FALSE);
        Delay(20);
        go(t == 0 ? 200 : t == 1 ? 40 : 70, t == 0 ? 50 : t == 1 ? 46 : 66);
        both("there");
        down();
        both("press");
        ActivateWindow(b);
        Delay(10);
        both("activated");
        go(80, 140);
        both("move over B");
        up();
        Delay(10);
        both("release");
        go(84, 144);
        both("move over B");
        ActivateWindow(b);
        Delay(10);
        both("activated");
        done();
    }

    for (t = 0; t < 3; t++) {
        P_SECTION(t == 0 ? "nothing held, A closes" : t == 1 ? "bool held, A closes" : "knob held, A closes");
        b = openB(FALSE);
        w = openA();
        Delay(20);
        go(t == 0 ? 200 : t == 1 ? 40 : 70, t == 0 ? 50 : t == 1 ? 46 : 66);
        down();
        both("press");
        closing = w;
        closed = 0;
        w = NULL;
        CreateNewProcTags(NP_Entry, (ULONG)closer, NP_Name, (ULONG)"closer", TAG_END);
        Delay(20);
        both(closed ? "closed" : "CloseWindow() waits");
        w = b;              /* the positions are B's from here on */
        b = NULL;
        go(60, 20);
        heard("moved      B", w);
        up();
        Delay(10);
        heard(closed ? "| released, closed B" : "| released, waits B", w);
        go(62, 24);
        heard("| moved B", w);
        probe_ch('\n');
        done();
    }

    CloseDevice((struct IORequest *)inp);
    return 0;
}
