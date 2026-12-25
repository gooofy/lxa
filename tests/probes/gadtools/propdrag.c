/*
 * Probe (Phase 281): GadTools sliders, scrollers and listviews, and a propgclass
 * gadget, whose knob is dragged with the mouse, vertically and horizontally;
 * and clicks beside the knob.  What GT_GetIMsg() reports and the level or top
 * line then.
 */
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GadToolsBase;
struct Library *GfxBase;

static struct Window *w;
static struct IOStdReq *inp;
static struct Gadget *gad;
static ULONG attr;              /* what tells the level: GTSL_Level, ...; PGA_Top: propgclass */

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

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, down ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE | (down ? IEQUALIFIER_LEFTBUTTON : 0), 0, 0);
}

/* the pots of the proportional gadget, and GACT_ACTIVEGADGET */
static void pots(void)
{
    struct Gadget *p;

    for (p = w->FirstGadget; p; p = p->NextGadget)
        if ((p->GadgetType & (GTYP_SYSGADGET | GTYP_GTYPEMASK)) == GTYP_PROPGADGET ||
            (attr == PGA_Top && p == gad)) {
            ps_kv("pots", ((struct PropInfo *)p->SpecialInfo)->HorizPot);
            ps_kv("", ((struct PropInfo *)p->SpecialInfo)->VertPot);
            if (p->Activation & GACT_ACTIVEGADGET)
                probe_s(" active");
            return;
        }
}

/* the pens across the middle of the gadget's knob, along the free axis */
static void pens(const char *label, WORD x, WORD y, BOOL vert)
{
    WORD i;

    probe_s(label);
    for (i = -16; i < 16; i++)
        probe_ch('0' + ReadPixel(w->RPort, vert ? x : x + i, vert ? y + i : y));
    probe_ch('\n');
}

static void state(void)
{
    struct IntuiMessage *m;
    LONG v = -1;

    Delay(1);
    while ((m = GT_GetIMsg(w->UserPort))) {
        if (m->Class == IDCMP_INTUITICKS) {
            GT_ReplyIMsg(m);
            continue;
        }
        probe_s(m->Class == IDCMP_GADGETDOWN ? " down" : m->Class == IDCMP_GADGETUP ? " up" :
                m->Class == IDCMP_MOUSEBUTTONS ? " button" : m->Class == IDCMP_MOUSEMOVE ? " move" : " other");
        if (m->Class != IDCMP_MOUSEBUTTONS && attr != PGA_Top)      /* propgclass leaves it undefined */
            ps_kv("", m->Code);
        GT_ReplyIMsg(m);
    }
    if (attr == PGA_Top)
        GetAttr(PGA_Top, gad, (ULONG *)&v);
    else
        GT_GetGadgetAttrs(gad, w, NULL, attr, (ULONG)&v, TAG_END);
    ps_kv(" at", v);
    pots();
    probe_s(" |");
}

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
    static const char *names[] = {
        "slider, vertical", "slider, horizontal", "scroller, vertical", "scroller, horizontal",
        "scroller, vertical, arrows", "listview", "propgclass, vertical"
    };
    static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
    static struct Node nodes[30];
    static struct List lines;
    struct Screen *scr;
    APTR vi;
    WORD k;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!GadToolsBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    NewList(&lines);
    for (k = 0; k < 30; k++) {
        nodes[k].ln_Name = (char *)"line";
        AddTail(&lines, &nodes[k]);
    }
    scr = LockPubScreen(NULL);
    vi = GetVisualInfo(scr, TAG_END);
    for (k = 0; k < 7; k++) {
        struct Gadget *list = NULL, *last;
        struct NewGadget ng;
        BOOL vert = k != 1 && k != 3;

        P_SECTION(names[k]);
        memset(&ng, 0, sizeof(ng));
        ng.ng_VisualInfo = vi;
        ng.ng_TextAttr = &topaz;
        ng.ng_LeftEdge = 20;
        ng.ng_TopEdge = 20;
        ng.ng_Width = vert && k != 5 ? 18 : 100;
        ng.ng_Height = vert ? 92 : 12;
        last = CreateContext(&list);
        attr = k < 2 ? GTSL_Level : k < 5 ? GTSC_Top : k == 5 ? GTLV_Top : PGA_Top;
        if (k < 2)
            gad = CreateGadget(SLIDER_KIND, last, &ng, GTSL_Min, 0, GTSL_Max, 10, GTSL_Level, 5,
                               PGA_Freedom, vert ? LORIENT_VERT : LORIENT_HORIZ,
                               GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
        else if (k < 5)
            gad = CreateGadget(SCROLLER_KIND, last, &ng, GTSC_Total, 20, GTSC_Visible, 5, GTSC_Top, 7,
                               PGA_Freedom, vert ? LORIENT_VERT : LORIENT_HORIZ, k == 4 ? GTSC_Arrows : TAG_IGNORE, 10,
                               GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
        else if (k == 5)
            gad = CreateGadget(LISTVIEW_KIND, last, &ng, GTLV_Labels, (ULONG)&lines, GTLV_Top, 10, TAG_END);
        else {
            gad = (struct Gadget *)NewObject(NULL, (STRPTR)"propgclass", GA_Left, 20, GA_Top, 20, GA_Width, 18, GA_Height, 92,
                                             PGA_Total, 20, PGA_Visible, 5, PGA_Top, 7, PGA_Freedom, FREEVERT,
                                             GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
            list = gad;
        }
        if (!gad)
            return 20;
        w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 130, WA_Title, (ULONG)"G",
                           WA_Activate, TRUE, WA_Gadgets, (ULONG)list,
                           WA_IDCMP, SLIDERIDCMP | SCROLLERIDCMP | LISTVIEWIDCMP | IDCMP_MOUSEBUTTONS, TAG_END);
        if (!w)
            return 20;
        GT_RefreshWindow(w, NULL);
        Delay(20);
        if (vert) {
            WORD x = k == 5 ? 112 : 28, y = k == 0 ? 66 : 60;

            pens("knob ", x, y, TRUE);
            go(x, y);
            button(TRUE);
            pens("held ", x, y, TRUE);
            button(FALSE);
            pens("after", x, y, TRUE);
            state();
            probe_ch('\n');
            drag("down", x, y, 0, 3, 8);
            if (attr == PGA_Top)
                SetGadgetAttrs(gad, w, NULL, PGA_Top, 7, TAG_END);
            else
                GT_SetGadgetAttrs(gad, w, NULL, attr, k < 2 ? 5 : k == 5 ? 10 : 7, TAG_END);
            drag("up, off the end", x, y, 30, -12, 5);
            drag("beside, below", x, k == 4 || k == 5 ? 85 : 108, 0, 0, 1);
            drag("again", x, k == 4 || k == 5 ? 85 : 108, 0, 0, 1);
            drag("beside, above", x, 23, 0, 0, 1);
            drag("again", x, 23, 0, 0, 1);
        } else {
            drag("right", k == 1 ? 70 : 65, 26, 3, 0, 8);
            GT_SetGadgetAttrs(gad, w, NULL, attr, k < 2 ? 5 : 7, TAG_END);
            drag("left, off the end", k == 1 ? 70 : 65, 26, -12, 10, 5);
            drag("beside, right", 112, 26, 0, 0, 1);
            drag("again", 112, 26, 0, 0, 1);
            drag("beside, left", 25, 26, 0, 0, 1);
            drag("again", 25, 26, 0, 0, 1);
        }
        CloseWindow(w);
        if (k == 6)
            DisposeObject((APTR)gad);
        else
            FreeGadgets(list);
    }
    FreeVisualInfo(vi);
    UnlockPubScreen(NULL, scr);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
