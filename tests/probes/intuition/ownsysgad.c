/*
 * Probe: a zoom gadget of the window whose type the program has cleared to use
 * it for itself (Directory Opus 5 does, for its listers): it is still drawn
 * with the frame, and a click is a gadget message of the program.  And what
 * the system gadgets look like while the button is held.
 * rdd: original look (prints the system gadgets, pixel by pixel)
 * rdd: the look is in \d+:\d( \d+:\d)*$
 * rdd: the look is in \b[0-3]{14}\b
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <graphics/gfxmacros.h>
#include <graphics/regions.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include <inline/graphics.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *scr;
static UWORD pens[] = { (UWORD)~0 };

static struct IOStdReq *g_ireq;
static struct Gadget *g_g;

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

    pp.iepp_Screen = scr;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

/* the pens of a row of the window */
static void row(struct Window *w, const char *label, WORD y)
{
    WORD x, from = 0, pen = -1;

    probe_s(label);
    for (x = 0; x <= w->Width; x++) {
        WORD p = x < w->Width ? (WORD)ReadPixel(&scr->RastPort, w->LeftEdge + x, w->TopEdge + y) : -1;

        if (p != pen) {
            if (pen >= 0) {
                probe_ch(' ');
                probe_dec(from);
                probe_ch(':');
                probe_dec(pen);
            }
            pen = p;
            from = x;
        }
    }
    probe_ch('\n');
}

static void messages(struct Window *w)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_s("  ");
        probe_s(m->Class == IDCMP_GADGETDOWN ? "GADGETDOWN" : m->Class == IDCMP_GADGETUP ? "GADGETUP" :
                m->Class == IDCMP_NEWSIZE ? "NEWSIZE" : "MOUSEBUTTONS");
        if (m->Class == IDCMP_MOUSEBUTTONS) {       /* the others: undefined */
            probe_s(" code ");
            probe_dec(m->Code);
        }
        probe_s(m->IAddress == (APTR)g_g ? ", the gadget\n" : "\n");
        ReplyMsg((struct Message *)m);
    }
}

/* the zoom gadget as a gadget of the program */
static void own_zoom(void)
{
    static struct IBox zoom = { 10, 20, 100, 60 };
    struct Window *w, *other;
    struct Gadget *g;
    UWORD type;
    WORD id;

    P_SECTION("own zoom gadget");
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 40, WA_Top, 20, WA_Width, 200,
                       WA_Height, 80, WA_Title, (ULONG)"Zoom", WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                       WA_Zoom, (ULONG)&zoom, WA_Activate, TRUE,
                       WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_NEWSIZE, TAG_END);
    if (!w)
        return;
    for (g = w->FirstGadget; g && (g->GadgetType & GTYP_SYSTYPEMASK) != GTYP_WZOOM; g = g->NextGadget)
        ;
    if (!g)
        return;
    Delay(10);
    row(w, "at first:", 5);
    type = g->GadgetType;
    id = g->GadgetID;
    g->GadgetType &= ~(GTYP_SYSTYPEMASK | GTYP_SYSGADGET);
    g->GadgetID = 13;
    row(w, "type cleared:", 5);
    SetWindowTitles(w, (STRPTR)"Other", (STRPTR)-1);
    row(w, "other title:", 5);
    RefreshWindowFrame(w);
    row(w, "RefreshWindowFrame():", 5);
    other = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 150, WA_Width, 100,
                           WA_Height, 40, WA_Activate, TRUE, TAG_END);
    Delay(10);
    row(w, "not active:", 5);
    SetWindowTitles(w, (STRPTR)"Third", (STRPTR)-1);
    row(w, "other title:", 5);
    ActivateWindow(w);
    Delay(10);
    row(w, "active:", 5);
    ChangeWindowBox(w, 40, 20, 240, 80);
    Delay(10);
    row(w, "larger:", 5);
    P_SECTION("clicked");
    g_g = g;
    point(w->LeftEdge + 205, w->TopEdge + 5);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    messages(w);
    row(w, "held:", 5);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    messages(w);
    row(w, "released:", 5);
    P_SECTION("released beside it");
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    messages(w);
    point(w->LeftEdge + 205, w->TopEdge + 40);
    row(w, "beside:", 5);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    messages(w);
    row(w, "released:", 5);
    P_SECTION("its own type again");
    g->GadgetType = type;
    g->GadgetID = id;
    point(w->LeftEdge + 205, w->TopEdge + 5);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    Delay(10);
    messages(w);
    probe_s("width ");
    probe_dec(w->Width);
    probe_ch(10);
    if (other)
        CloseWindow(other);
    CloseWindow(w);
}

/* a system gadget as it is, while the button is held over it and beside it */
static void held(struct Window *w, const char *name, WORD x, WORD y)
{
    P_SECTION(name);
    point(w->LeftEdge + x, w->TopEdge + y);
    row(w, "before:", y);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    row(w, "held:", y);
    point(w->LeftEdge + x, w->TopEdge + 40);
    row(w, "beside:", y);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    row(w, "released:", y);
    messages(w);
}

/* the image of the size gadget without its edges: 3.1 draws the outline of the
 * new window over them, lxa sizes the window at once */
static void size_image(struct Window *w, const char *label)
{
    WORD x, y;

    probe_s(label);
    for (y = w->Height - 8; y < w->Height - 2; y++) {
        probe_ch(' ');
        for (x = w->Width - 16; x < w->Width - 2; x++)
            probe_dec(ReadPixel(&scr->RastPort, w->LeftEdge + x, w->TopEdge + y));
    }
    probe_ch('\n');
}

static void system_gadgets(void)
{
    struct Window *w;

    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 40, WA_Top, 20, WA_Width, 200,
                       WA_Height, 80, WA_Title, (ULONG)"Zoom", WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                       WA_SizeGadget, TRUE, WA_CloseGadget, TRUE, WA_MinWidth, 50, WA_MinHeight, 40,
                       WA_MaxWidth, -1, WA_MaxHeight, -1, WA_Activate, TRUE,
                       WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_NEWSIZE, TAG_END);
    if (!w)
        return;
    Delay(10);
    held(w, "close", 5, 5);
    held(w, "zoom", 165, 5);
    held(w, "depth", 190, 5);
    P_SECTION("size");
    size_image(w, "before:");
    point(w->LeftEdge + 190, w->TopEdge + 74);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    size_image(w, "held:");
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    size_image(w, "released:");
    messages(w);
    CloseWindow(w);
}

int main(void)
{
    struct MsgPort *port;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    port = CreateMsgPort();
    g_ireq = (struct IOStdReq *)CreateIORequest(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_ireq, 0))
        return 0;
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000,
                         SA_Title, (ULONG)"Probe", SA_Pens, (ULONG)pens, TAG_END);
    if (!scr)
        return 0;
    own_zoom();
    system_gadgets();
    CloseScreen(scr);
    CloseDevice((struct IORequest *)g_ireq);
    DeleteIORequest((struct IORequest *)g_ireq);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
