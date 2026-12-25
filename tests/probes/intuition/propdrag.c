/*
 * Probe (Phase 281): the knob of a proportional gadget dragged with the mouse
 * along one or both axes: the pots after each move, also past the ends and with
 * the pointer beside the gadget; and clicks beside the knob.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Window *w;
static struct IOStdReq *inp;
static struct PropInfo pi;
static struct Image im;
static struct Gadget g;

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
}

static void go(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void state(void)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_s(m->Class == IDCMP_GADGETDOWN ? " down" : m->Class == IDCMP_GADGETUP ? " up" :
                m->Class == IDCMP_MOUSEBUTTONS ? " button" : m->Class == IDCMP_MOUSEMOVE ? "" : " other");
        ReplyMsg((struct Message *)m);
    }
    ps_kv("", pi.HorizPot);
    ps_kv("", pi.VertPot);
    if (pi.Flags & KNOBHIT)
        probe_s(" hit");
    if (g.Activation & GACT_ACTIVEGADGET)
        probe_s(" active");
    probe_s(" |");
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, down ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE | (down ? IEQUALIFIER_LEFTBUTTON : 0), 0, 0);
    Delay(1);
}

static void reset(UWORD hpot, UWORD vpot, UWORD hbody, UWORD vbody)
{
    NewModifyProp(&g, w, NULL, pi.Flags, hpot, vpot, hbody, vbody, 1);
    pi.Flags &= ~KNOBHIT;
}

/* the pens of the knob and beside it */
static void pens(const char *label)
{
    WORD i;

    probe_s(label);
    for (i = 0; i < 40; i++)
        probe_ch('0' + ReadPixel(w->RPort, g.LeftEdge + 30 + i, g.TopEdge + 40));
    probe_ch(' ');
    for (i = 0; i < 40; i++)
        probe_ch('0' + ReadPixel(w->RPort, g.LeftEdge + 50, g.TopEdge + 20 + i));
    probe_ch('\n');
}

/* where along the gadget a press hits the knob */
static void hits(UWORD pot)
{
    WORD i, first = -1, last = -1;
    BOOL vert = (pi.Flags & FREEVERT) != 0;

    for (i = 0; i < (vert ? 80 : 100); i++) {
        reset(pot, pot, 0x2000, 0x2000);
        go(vert ? 70 : 20 + i, vert ? 20 + i : 60);
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
        if (pi.Flags & KNOBHIT) {
            if (first < 0)
                first = i;
            last = i;
        }
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    }
    ps_kv(" pot", pot);
    ps_kv("from", first);
    ps_kv("to", last);
}

/* press at (x, y) after a move to there, then n moves by (dx, dy), release */
static void drag(const char *label, WORD x, WORD y, WORD dx, WORD dy, WORD n)
{
    probe_s(label);
    probe_ch(':');
    go(x - 1, y - 1);
    go(x, y);
    button(TRUE);
    state();
    while (n--) {
        x += dx;
        y += dy;
        go(x, y);
        state();
    }
    button(FALSE);
    state();
    probe_ch('\n');
}

int main(void)
{
    static const struct { const char *name; UWORD flags; } kinds[] = {
        { "FREEHORIZ", FREEHORIZ | AUTOKNOB }, { "FREEVERT", FREEVERT | AUTOKNOB },
        { "FREEHORIZ | FREEVERT", FREEHORIZ | FREEVERT | AUTOKNOB },
        { "FREEVERT, PROPNEWLOOK", FREEVERT | AUTOKNOB | PROPNEWLOOK },
        { "FREEVERT, PROPBORDERLESS", FREEVERT | AUTOKNOB | PROPBORDERLESS }
    };
    WORD k;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    for (k = 0; k < 5; k++) {
        P_SECTION(kinds[k].name);
        memset(&g, 0, sizeof(g));
        g.LeftEdge = 20;
        g.TopEdge = 20;
        g.Width = 100;
        g.Height = 80;
        g.Activation = GACT_IMMEDIATE | GACT_RELVERIFY | GACT_FOLLOWMOUSE;
        g.GadgetType = GTYP_PROPGADGET;
        g.SpecialInfo = &pi;
        g.GadgetRender = &im;
        memset(&pi, 0, sizeof(pi));
        pi.Flags = kinds[k].flags;
        pi.HorizPot = pi.VertPot = 0x8000;
        pi.HorizBody = pi.VertBody = 0x4000;
        w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 130, WA_Title, (ULONG)"R",
                           WA_Activate, TRUE, WA_Gadgets, (ULONG)&g,
                           WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_END);
        if (!w)
            return 20;
        Delay(20);
        drag("in the middle, by (3, 2)", 70, 60, 3, 2, 5);
        reset(0x8000, 0x8000, 0x4000, 0x4000);
        drag("again", 70, 60, 3, 2, 5);
        reset(0x8000, 0x8000, 0x4000, 0x4000);
        drag("knob's upper left", 62, 54, -7, -6, 5);
        reset(0x8000, 0x8000, 0x4000, 0x4000);
        drag("back from past the end", 70, 60, 40, 30, 1);
        reset(0x8000, 0x8000, 0x2000, 0x1000);
        drag("smaller knob", 70, 60, 1, 1, 6);
        reset(0x8000, 0x8000, 0xffff, 0xffff);
        drag("knob fills it", 70, 60, 5, 5, 1);
        reset(0x8000, 0x8000, 0x2000, 0x2000);
        drag("beside, before", 26, 24, 4, 4, 2);
        drag("again", 26, 24, 4, 4, 2);
        reset(0x8000, 0x8000, 0x2000, 0x2000);
        drag("beside, after", 112, 94, -4, -4, 2);
        drag("again", 112, 94, 0, 0, 1);
        drag("again", 112, 94, 0, 0, 1);
        drag("again", 112, 94, 0, 0, 1);
        reset(0x8000, 0x8000, 0x2000, 0x2000);
        drag("left of it, same height", 26, 60, 0, 0, 1);
        reset(0x8000, 0x8000, 0x2000, 0x2000);
        drag("above it, same place", 70, 24, 0, 0, 1);
        reset(0x100, 0x100, 0x2000, 0x2000);
        drag("less than a page left, after", 112, 94, 0, 0, 1);
        drag("before", 24, 23, 0, 0, 1);
        reset(0x8000, 0x8000, 0x4000, 0x4000);
        pens("knob ");
        go(70, 60);
        button(TRUE);
        pens("held ");
        button(FALSE);
        pens("after");
        if (k != 2) {
            probe_s("hits:");
            ModifyIDCMP(w, 0);
            hits(60854);
            probe_ch('\n');
        }
        CloseWindow(w);
    }
    /* on 16 colours the held knob is inverted, not in another pen */
    P_SECTION("4 planes");
    {
        struct Screen *scr = OpenScreenTags(NULL, SA_Depth, 4, SA_Title, (ULONG)"S", TAG_END);

        pi.Flags = FREEHORIZ | AUTOKNOB;
        pi.HorizPot = 0x8000;
        pi.HorizBody = 0x4000;
        w = scr ? OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 130,
                                 WA_Activate, TRUE, WA_Gadgets, (ULONG)&g, TAG_END) : NULL;
        if (!w)
            return 20;
        Delay(20);
        pens("knob ");
        go(70, 60);
        button(TRUE);
        pens("held ");
        button(FALSE);
        CloseWindow(w);
        CloseScreen(scr);
    }
    CloseDevice((struct IORequest *)inp);
    return 0;
}
