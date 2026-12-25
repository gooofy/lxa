/*
 * Probe (Phase 281): the knob of a proportional gadget dragged with the mouse
 * along one or both axes: the pots after each move, also past the ends and with
 * the pointer beside the gadget; and clicks beside the knob.  Then the same with
 * an image of the program's own as the knob.
 */
#include <exec/types.h>
#include <exec/memory.h>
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

/* a knob of the program's own, 20 x 12 in pens 3 and 1, in the same 100 x 80 gadget */
static UWORD *own_bits;     /* chip memory */

static void own_place(const char *label)
{
    WORD x, y, x0 = 999, y0 = 999, x1 = -1, y1 = -1;

    for (y = 0; y < g.Height; y++)
        for (x = 0; x < g.Width; x++)
            if (ReadPixel(w->RPort, g.LeftEdge + x, g.TopEdge + y) & 2) {
                x0 = x < x0 ? x : x0;
                x1 = x > x1 ? x : x1;
                y0 = y < y0 ? y : y0;
                y1 = y > y1 ? y : y1;
            }
    probe_s(label);
    probe_dec(x0); probe_ch(','); probe_dec(y0); probe_ch('-'); probe_dec(x1); probe_ch(','); probe_dec(y1);
    probe_s(" image at "); probe_dec(im.LeftEdge); probe_ch(','); probe_dec(im.TopEdge);
}

/* row 40 and row 5 of the gadget, column 50 and column 8 */
static void own_pens(const char *label)
{
    WORD i;

    probe_s(label);
    for (i = 0; i < 80; i++)
        probe_ch('0' + ReadPixel(w->RPort, g.LeftEdge + i, g.TopEdge + (pi.Flags & FREEVERT ? 40 : 5)));
    probe_ch(' ');
    for (i = 0; i < 80; i++)
        probe_ch('0' + ReadPixel(w->RPort, g.LeftEdge + (pi.Flags & FREEHORIZ ? 50 : 8), g.TopEdge + i));
    probe_ch('\n');
}

static void own(const char *name, UWORD flags)
{
    /* on the knob: in the middle of a free axis, at the start of a locked one */
    WORD x = flags & FREEHORIZ ? 70 : 34, y = flags & FREEVERT ? 60 : 27;

    P_SECTION(name);
    pi.Flags = flags;
    pi.HorizPot = pi.VertPot = 0x8000;
    pi.HorizBody = pi.VertBody = 0x4000;
    im.LeftEdge = im.TopEdge = 0;
    im.Width = 20;
    im.Height = 12;
    im.Depth = 2;
    im.ImageData = own_bits;
    im.PlanePick = 3;
    im.PlaneOnOff = 0;
    g.Flags = GFLG_GADGIMAGE;
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 130, WA_Title, (ULONG)"R",
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)&g,
                       WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_END);
    if (!w)
        return;
    Delay(20);
    own_place("knob at "); probe_ch('\n');
    drag("by (3, 2)", x, y, 3, 2, 5);
    own_place("knob at "); probe_ch('\n');
    reset(0x8000, 0x8000, 0x4000, 0x4000);
    drag("to the upper left", x - 4, y - 3, -7, -6, 6);
    own_place("knob at "); probe_ch('\n');
    reset(0x8000, 0x8000, 0x4000, 0x4000);
    drag("past the end and back", x, y, 60, 50, 1);
    reset(0x8000, 0x8000, 0x4000, 0x4000);
    go(x, y);
    button(TRUE);
    own_pens("held  ");
    go(x + 5, y + 5);
    own_pens("moved ");
    button(FALSE);
    own_pens("after ");
    state();
    probe_ch('\n');
    reset(0x8000, 0x8000, 0x2000, 0x2000);
    drag("beside, before", 26, 24, 4, 4, 2);
    reset(0x8000, 0x8000, 0x2000, 0x2000);
    drag("beside, after", 112, 94, -4, -4, 2);
    drag("again", 112, 94, 0, 0, 1);
    reset(0x8000, 0x8000, 0xffff, 0xffff);
    drag("bodies 0xffff", x, y, 5, 5, 1);
    ModifyIDCMP(w, 0);
    if (flags == FREEHORIZ || flags == FREEVERT) {
        WORD i, first = -1, last = -1;
        BOOL vert = (flags & FREEVERT) != 0;

        probe_s("hits:");
        for (i = 0; i < 80; i++) {
            BOOL along = i < 45;
            WORD k = along ? i + 25 : i - 45;

            if (i == 45) {
                ps_kv("along the free axis from", first); ps_kv("to", last);
                first = last = -1;
            }
            reset(0x8000, 0x8000, 0x2000, 0x2000);
            if (along)
                go(vert ? x : 20 + k, vert ? 20 + k : y);
            else
                go(vert ? 20 + k : x, vert ? y : 20 + k);
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
            if (pi.Flags & KNOBHIT) {
                if (first < 0)
                    first = k;
                last = k;
            }
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        }
        ps_kv("across it from", first); ps_kv("to", last);
        probe_ch('\n');
    }
    ModifyIDCMP(w, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE);
    /* the image has a place of its own */
    reset(0x8000, 0x8000, 0x4000, 0x4000);
    im.LeftEdge = 5;
    im.TopEdge = 3;
    RefreshGList(&g, w, NULL, 1);
    own_place("image at 5, 3: "); probe_ch('\n');
    drag("by (3, 2)", x + 5, y + 3, 3, 2, 2);
    own_place("knob at "); probe_ch('\n');
    reset(0x8123, 0x8123, 0x4000, 0x4000);
    drag("only down", x + 5, y + 3, 0, 3, 2);
    reset(0x8123, 0x8123, 0x4000, 0x4000);
    drag("only right", x + 5, y + 3, 3, 0, 2);
    im.LeftEdge = im.TopEdge = 0;
    reset(0x8123, 0x8123, 0x4000, 0x4000);
    drag("no move", x, y, 0, 0, 2);
    drag("at 0, 0, only down", x, y, 0, 3, 2);
    reset(0x8123, 0x8123, 0x4000, 0x4000);
    drag("at 0, 0, only right", x, y, 3, 0, 2);
    reset(100, 100, 0x4000, 0x4000);
    drag("small pots, only right", 32, 28, 3, 0, 2);
    reset(100, 100, 0x4000, 0x4000);
    drag("small pots, only down", 32, 28, 0, 3, 2);
    /* as far as it goes, and further */
    im.LeftEdge = 100 - 20 - (flags & PROPBORDERLESS ? 0 : flags & PROPNEWLOOK ? 2 : 8);
    im.TopEdge = 80 - 12 - (flags & PROPBORDERLESS ? 0 : flags & PROPNEWLOOK ? 2 : 4);
    RefreshGList(&g, w, NULL, 1);
    reset(0x8123, 0x8123, 0x4000, 0x4000);
    drag("at the other end", flags & FREEHORIZ ? 70 : 105, flags & FREEVERT ? 60 : 90, 3, 2, 2);
    own_place("knob at "); probe_ch('\n');
    im.LeftEdge = 78;
    im.TopEdge = 70;
    RefreshGList(&g, w, NULL, 1);
    reset(0x8123, 0x8123, 0x4000, 0x4000);
    drag("past the other end", flags & FREEHORIZ ? 70 : 110, flags & FREEVERT ? 60 : 96, 3, 2, 2);
    own_place("knob at "); probe_ch('\n');
    CloseWindow(w);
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
        reset(0x8123, 0x8123, 0x4000, 0x4000);
        drag("no move", 70, 60, 0, 0, 2);
        drag("only down", 70, 60, 0, 3, 2);
        reset(0x8123, 0x8123, 0x4000, 0x4000);
        drag("only right", 70, 60, 3, 0, 2);
        reset(100, 100, 0x4000, 0x4000);
        drag("small pots, only right", 32, 28, 3, 0, 2);
        reset(100, 100, 0x4000, 0x4000);
        drag("small pots, only down", 32, 28, 0, 3, 2);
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
    own_bits = AllocMem(2 * 12 * 2 * sizeof(UWORD), MEMF_CHIP);
    if (!own_bits)
        return 20;
    for (k = 0; k < 2 * 12 * 2; k++)
        own_bits[k] = k & 1 ? 0xf000 : k < 2 * 12 && (k & 4) ? 0xf0f0 : 0xffff;
    own("own knob, FREEHORIZ", FREEHORIZ);
    own("own knob, FREEVERT", FREEVERT);
    own("own knob, FREEHORIZ | FREEVERT", FREEHORIZ | FREEVERT);
    own("own knob, FREEVERT, PROPNEWLOOK", FREEVERT | PROPNEWLOOK);
    own("own knob, FREEHORIZ, PROPBORDERLESS", FREEHORIZ | PROPBORDERLESS);
    own("own knob, neither", 0);
    FreeMem(own_bits, 2 * 12 * 2 * sizeof(UWORD));
    CloseDevice((struct IORequest *)inp);
    return 0;
}
