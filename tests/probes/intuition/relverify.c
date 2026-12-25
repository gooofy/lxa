/*
 * Probe (Phase 281): what a window gets when the left button is pressed over
 * a gadget and released over it or beside it, for gadgets with and without
 * GACT_RELVERIFY: plain boolean, toggling, proportional, string, and
 * GadTools gadgets (Activation as GadTools sets it).
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct Library *GadToolsBase;
struct GfxBase *GfxBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_s;
static struct Window *g_w;
static BOOL g_pens;
static BOOL g_codes;        /* the gadget defines Code, for GT_GetIMsg() */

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
    Delay(3);
}

static void point(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

static struct IntuiMessage *get_message(void)
{
    return g_codes ? GT_GetIMsg(g_w->UserPort) : (struct IntuiMessage *)GetMsg(g_w->UserPort);
}

static void reply_message(struct IntuiMessage *m)
{
    if (g_codes)
        GT_ReplyIMsg(m);
    else
        ReplyMsg((struct Message *)m);
}

static void messages(void)
{
    struct IntuiMessage *m;

    while ((m = get_message()))
    {
        if (m->Class == IDCMP_MOUSEBUTTONS)
            probe_s(m->Code == SELECTDOWN ? " button-down" : m->Code == SELECTUP ? " button-up" : " button");
        else if (!g_codes || m->Class != IDCMP_GADGETDOWN)      /* 3.1's GT_GetIMsg() keeps it: Phase 256 */
            probe_s(m->Class == IDCMP_GADGETDOWN ? " gadgetdown" : m->Class == IDCMP_GADGETUP ? " gadgetup" : " other");
        if (m->Class == IDCMP_GADGETUP && g_codes)
        {
            probe_s(" code ");
            probe_dec(m->Code);
        }
        reply_message(m);
    }
}

/* GFLG_SELECTED, and the pen in the middle of the gadget (plain booleans) */
static void state(struct Gadget *g)
{
    probe_s(g->Flags & GFLG_SELECTED ? " (selected" : " (not selected");
    if (g_pens)
    {
        probe_s(", pen ");
        probe_dec(ReadPixel(g_w->RPort, g->LeftEdge + 40, g->TopEdge + 10));
    }
    probe_ch(')');
}

static void press(struct Gadget *g, WORD x, WORD y, const char *what)
{
    probe_s("  "); probe_s(what); probe_s(" press:");
    point(g->LeftEdge + 5, g->TopEdge + 5);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE, NULL);
    messages();
    state(g);
    probe_s(", move:");
    point(x, y);
    messages();
    state(g);
    probe_s(", release:");
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    messages();
    state(g);
    probe_ch('\n');
}

static void both(const char *name, struct Gadget *g)
{
    probe_s(name);
    probe_s(": Activation "); probe_hex(g->Activation, 4); probe_ch('\n');
    press(g, g->LeftEdge + 6, g->TopEdge + 6, "over it");
    press(g, 310, 190, "beside it");
    /* the string gadgets let go of the keyboard */
    point(300, 180);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE, NULL);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    {
        struct IntuiMessage *m;

        while ((m = get_message()))
            reply_message(m);
    }
}

static struct Gadget *open_with(struct Gadget *g)
{
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 320, WA_Height, 200,
                         WA_Borderless, TRUE, WA_Activate, TRUE, WA_IDCMP,
                         IDCMP_MOUSEBUTTONS | IDCMP_GADGETDOWN | IDCMP_GADGETUP, WA_Gadgets, g, TAG_END);
    Delay(10);
    return g;
}

static const struct { const char *name; UWORD activation, type; } g_kinds[] = {
    {"boolean", 0, GTYP_BOOLGADGET},
    {"boolean immediate", GACT_IMMEDIATE, GTYP_BOOLGADGET},
    {"boolean relverify", GACT_RELVERIFY, GTYP_BOOLGADGET},
    {"toggle", GACT_TOGGLESELECT, GTYP_BOOLGADGET},
    {"toggle immediate", GACT_TOGGLESELECT | GACT_IMMEDIATE, GTYP_BOOLGADGET},
    {"toggle relverify", GACT_TOGGLESELECT | GACT_RELVERIFY, GTYP_BOOLGADGET},
    {"prop", 0, GTYP_PROPGADGET},
    {"prop immediate", GACT_IMMEDIATE, GTYP_PROPGADGET},
    {"string", 0, GTYP_STRGADGET},
    {"string immediate", GACT_IMMEDIATE, GTYP_STRGADGET},
};

static const struct { const char *name; ULONG kind; } g_gt[] = {
    {"GadTools button", BUTTON_KIND},
    {"GadTools checkbox", CHECKBOX_KIND},
    {"GadTools slider", SLIDER_KIND},
    {"GadTools scroller", SCROLLER_KIND},
    {"GadTools string", STRING_KIND},
    {"GadTools palette", PALETTE_KIND},
};

int main(void)
{
    static UBYTE text[20], undo[20];
    struct MsgPort *port = CreateMsgPort();
    APTR vi;
    ULONG i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GadToolsBase = OpenLibrary("gadtools.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GadToolsBase || !GfxBase || !g_ireq || OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, TAG_END);
    vi = GetVisualInfoA(g_s, NULL);

    for (i = 0; i < sizeof(g_kinds) / sizeof(g_kinds[0]); i++)
    {
        struct Gadget g;
        struct PropInfo pi;
        struct StringInfo si;
        struct Image knob;

        memset(&g, 0, sizeof(g));
        memset(&pi, 0, sizeof(pi));
        memset(&si, 0, sizeof(si));
        memset(&knob, 0, sizeof(knob));
        g.LeftEdge = 20;
        g.TopEdge = 30;
        g.Width = 80;
        g.Height = 20;
        g.Flags = GFLG_GADGHCOMP;
        g.Activation = g_kinds[i].activation;
        g.GadgetType = g_kinds[i].type;
        if (g.GadgetType == GTYP_PROPGADGET)
        {
            pi.Flags = AUTOKNOB | FREEHORIZ;
            pi.HorizBody = 0x4000;
            g.SpecialInfo = &pi;
            g.GadgetRender = &knob;
        }
        if (g.GadgetType == GTYP_STRGADGET)
        {
            si.Buffer = text;
            si.UndoBuffer = undo;
            si.MaxChars = sizeof(text);
            g.SpecialInfo = &si;
        }
        g_pens = g.GadgetType == GTYP_BOOLGADGET;
        both(g_kinds[i].name, open_with(&g));
        g_pens = FALSE;
        CloseWindow(g_w);
    }

    for (i = 0; i < sizeof(g_gt) / sizeof(g_gt[0]); i++)
    {
        struct Gadget *list = NULL, *g;
        struct NewGadget ng;

        memset(&ng, 0, sizeof(ng));
        ng.ng_LeftEdge = 20;
        ng.ng_TopEdge = 30;
        ng.ng_Width = 80;
        ng.ng_Height = 20;
        ng.ng_TextAttr = g_s->Font;
        ng.ng_VisualInfo = vi;
        g = CreateContext(&list);
        g = CreateGadget(g_gt[i].kind, g, &ng, GTPA_Depth, 2, GTSC_Total, 10, GTSC_Visible, 5, TAG_END);
        if (!g)
        {
            probe_s(g_gt[i].name); probe_s(": none\n");
            continue;
        }
        open_with(list);
        GT_RefreshWindow(g_w, NULL);
        both(g_gt[i].name, g);
        if (g_gt[i].kind == PALETTE_KIND)
        {
            g_codes = TRUE;
            both("... by GT_GetIMsg()", g);
            g_codes = FALSE;
        }
        CloseWindow(g_w);
        FreeGadgets(list);
    }

    FreeVisualInfo(vi);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
