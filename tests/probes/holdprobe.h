/*
 * holdprobe.h - two windows, A with a string gadget, a boolean gadget and a
 * knob, B without, and events written to input.device: for the probes about
 * what the user holds with the mouse (intuition/gadheld, intuition/actgadget;
 * Phase 281).
 */
#ifndef LXA_HOLDPROBE_H
#define LXA_HOLDPROBE_H

#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <dos/dostags.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GadToolsBase;
struct Library *GfxBase;

static struct Window *w, *b;
static struct IOStdReq *inp;
static struct PropInfo pi;
static struct Image im;
static struct Gadget g[3];
static UBYTE buf[20], undo[20];
static struct StringInfo si = { buf, undo, 0, 20 };

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = b->WScreen;
        pp.iepp_Position.X = 50 + x;
        pp.iepp_Position.Y = 12 + y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    Delay(2);
}

/* x, y: in A at its first place */
static void go(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void press(UWORD code, BOOL on)
{
    event(IECLASS_RAWMOUSE, on ? code : code | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE | (!on ? 0 : code == IECODE_LBUTTON ? IEQUALIFIER_LEFTBUTTON : IEQUALIFIER_RBUTTON), 0, 0);
}

static void down(void)
{
    press(IECODE_LBUTTON, TRUE);
}

static void up(void)
{
    press(IECODE_LBUTTON, FALSE);
}

static void key(UWORD code)
{
    event(IECLASS_RAWKEY, code, 0, 0, 0);
    event(IECLASS_RAWKEY, code | IECODE_UP_PREFIX, 0, 0, 0);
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
                m->Class == IDCMP_MOUSEBUTTONS ? "button" : m->Class == IDCMP_VANILLAKEY ? "key" :
                m->Class == IDCMP_ACTIVEWINDOW ? "active" : m->Class == IDCMP_INACTIVEWINDOW ? "inactive" : "other");
        if (m->Class == IDCMP_MOUSEBUTTONS || m->Class == IDCMP_VANILLAKEY) {
            probe_ch('(');
            probe_hex(m->Code, 2);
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
}

static void state(struct Gadget *gad)
{
    ps_kv("selected", (gad->Flags & GFLG_SELECTED) != 0);
    ps_kv("active", (gad->Activation & GACT_ACTIVEGADGET) != 0);
    if (gad == &g[0]) {
        ps_str("text", (const char *)buf);
        ps_kv("pos", si.BufferPos);
    }
    if (gad == &g[2]) {
        ps_kx("pots", pi.HorizPot, 4);
        ps_kx("", pi.VertPot, 4);
        ps_kx("bodies", pi.HorizBody, 4);
        ps_kx("", pi.VertBody, 4);
    }
    probe_ch('\n');
}

#define IDC IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_VANILLAKEY | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW

static void setup(void)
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
    memset(&pi, 0, sizeof(pi));
    pi.Flags = FREEHORIZ | AUTOKNOB;
    pi.HorizPot = 0x8000;
    pi.HorizBody = 0x2000;
    pi.VertBody = 0xffff;
    strcpy((char *)buf, "abcdef");
    si.BufferPos = 0;
    b = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 120, WA_Width, 240, WA_Height, 80, WA_Title, (ULONG)"B",
                       WA_Activate, FALSE, WA_IDCMP, IDC, TAG_END);
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 12, WA_Width, 240, WA_Height, 99, WA_Title, (ULONG)"A",
                       WA_Activate, TRUE, WA_DragBar, TRUE, WA_Gadgets, (ULONG)g, WA_IDCMP, IDC, TAG_END);
    Delay(12);
}

static void done(void)
{
    if (w)
        CloseWindow(w);
    if (b)
        CloseWindow(b);
    w = b = NULL;
    Delay(5);
}

/* what may wait for the button is done by a process of its own */
static struct Window *op_win;
static struct Gadget *op_gad;
static volatile WORD op_done;

static void remover(void)
{
    RemoveGList(op_win, op_gad, 1);
    op_done = 1;
}

static void closer(void)
{
    CloseWindow(op_win);
    op_done = 1;
}

static void start(void (*func)(void), struct Window *win, struct Gadget *gad)
{
    op_win = win;
    op_gad = gad;
    op_done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)func, NP_Name, (ULONG)"op", TAG_END);
    Delay(12);
}

/* what the string gadget's box shows */
static LONG drawn(void)
{
    WORD x, y;
    LONG n = 0;

    for (y = 20; y < 32; y++)
        for (x = 20; x < 120; x++)
            n = n * 3 + ReadPixel(w->RPort, x, y);
    return n;
}

static const char *const names[] = { "string gadget", "boolean gadget", "knob" };

static void press_at(WORD i)
{
    go(70, 26 + i * 20);
    down();
}

static struct IntuiText mt = { 0, 1, JAM2, 0, 0, NULL, (UBYTE *)"Item" };
static struct MenuItem item = { NULL, 0, 0, 100, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &mt };
static struct Menu menu = { NULL, 2, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &item };

static BOOL hold_init(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return FALSE;
    return TRUE;
}

#endif
