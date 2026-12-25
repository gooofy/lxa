/*
 * Probe (Phase 281): which gadgets Intuition draws without being asked to.
 * Before each event all of the window is filled with pen 3.  Then two pixels
 * of every gadget are printed: one on its image (2: drawn, it is selected and
 * complemented) and one beside the image (3 as filled, 0 complemented once, 3
 * again when twice; 0 also where a grown window is empty).  "title": a pixel
 * of the title bar; "system": system gadgets with a pixel
 * that is not pen 3.  A requester also shows its last pixel, which is not
 * filled: 1 where the requester ends.  (Sizing: probe intuition/gadsizing.)
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_s;
static struct Window *g_w;

/* on the screen */
static UBYTE pen(WORD x, WORD y)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    LONG at = (LONG)y * bm->BytesPerRow + (x >> 3);
    UBYTE bit = 0x80 >> (x & 7);

    return (bm->Planes[0][at] & bit ? 1 : 0) | (bm->Planes[1][at] & bit ? 2 : 0);
}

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
    Delay(1);
}

static void point(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | (down ? 0 : IECODE_UP_PREFIX), IEQUALIFIER_RELATIVEMOUSE, NULL);
}


enum { PLAIN, WIDE, LOWER, LEFT, RIGHT, TOP, STRAY, GADGETS };
static const char *g_names[GADGETS] = {"plain", "relwidth", "relright", "leftborder", "rightborder", "topborder", "in the right border undeclared"};

static UWORD __chip g_bits[] = {0xff00, 0xff00, 0xff00, 0xff00, 0xff00, 0xff00};
static struct Image g_image = {2, 2, 8, 6, 1, g_bits, 1, 0, NULL};
static struct Gadget g_g[GADGETS], g_rg[2];
static struct Requester g_r[2];
static struct Window *g_o;
static BOOL g_gzz;

static void gadget(struct Gadget *g, WORD x, WORD y, WORD w, WORD h, UWORD flags, UWORD activation, struct Gadget *next)
{
    memset(g, 0, sizeof(*g));
    g->LeftEdge = x;
    g->TopEdge = y;
    g->Width = w;
    g->Height = h;
    g->Flags = GFLG_GADGHCOMP | GFLG_GADGIMAGE | GFLG_SELECTED | flags;
    g->Activation = GACT_TOGGLESELECT | GACT_RELVERIFY | activation;
    g->GadgetType = GTYP_BOOLGADGET;
    g->GadgetRender = &g_image;
    g->NextGadget = next;
}

static void fill_layer(struct RastPort *rp, WORD w, WORD h)
{
    struct RastPort own = *rp;

    SetAPen(&own, 3);
    SetDrMd(&own, JAM1);
    RectFill(&own, 0, 0, w - 1, h - 1);
}

static void fill(void)
{
    WORD i;

    WaitBlit();
    if (g_gzz)
        fill_layer(g_w->BorderRPort, g_w->Width, g_w->Height);
    fill_layer(g_w->RPort, g_gzz ? g_w->GZZWidth : g_w->Width, g_gzz ? g_w->GZZHeight : g_w->Height);
    for (i = 0; i < 2; i++)
        if (g_r[i].Flags & REQACTIVE)
            fill_layer(g_r[i].ReqLayer->rp, g_r[i].Width - 1, g_r[i].Height - 1);
}

static void box(struct Gadget *g, WORD *x, WORD *y)
{
    BOOL inner = g_gzz && !(g->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET));
    WORD w = inner ? g_w->GZZWidth : g_w->Width, h = inner ? g_w->GZZHeight : g_w->Height;

    *x = g_w->LeftEdge + (inner ? g_w->BorderLeft : 0) + g->LeftEdge + (g->Flags & GFLG_RELRIGHT ? w - 1 : 0);
    *y = g_w->TopEdge + (inner ? g_w->BorderTop : 0) + g->TopEdge + (g->Flags & GFLG_RELBOTTOM ? h - 1 : 0);
}

static void two(WORD x, WORD y)
{
    probe_ch(' ');
    probe_dec(pen(x + 4, y + 4));
    probe_dec(pen(x + 10, y + 8));
}

static void look(const char *what)
{
    struct Gadget *g;
    WORD i, x, y, w, h;

    Delay(8);
    WaitBlit();
    probe_s("  "); probe_s(what); probe_ch(':');
    for (i = 0; i < GADGETS; i++)
    {
        box(&g_g[i], &x, &y);
        two(x, y);
    }
    probe_s(", title ");
    probe_dec(pen(g_w->LeftEdge + g_w->Width / 2, g_w->TopEdge + 3));
    probe_s(", system ");
    for (g = g_w->FirstGadget; g; g = g->NextGadget)
    {
        UWORD type = g->GadgetType & GTYP_SYSTYPEMASK;
        BOOL drawn = FALSE;

        if (!(g->GadgetType & GTYP_SYSGADGET) || type == GTYP_WDRAGGING)
            continue;
        box(g, &x, &y);
        for (h = 1; h < g->Height - 1; h++)
            for (w = 1; w < g->Width - 1; w++)
                if (pen(x + w, y + h) != 3)
                    drawn = TRUE;
        probe_ch(drawn ? 'd' : '-');
    }
    for (i = 0; i < 2; i++)
        if (g_r[i].Flags & REQACTIVE)
        {
            probe_s(", requester ");
            probe_dec(i + 1);
            two(g_w->LeftEdge + (g_gzz ? g_w->BorderLeft : 0) + g_r[i].LeftEdge + g_rg[i].LeftEdge,
                g_w->TopEdge + (g_gzz ? g_w->BorderTop : 0) + g_r[i].TopEdge + g_rg[i].TopEdge);
            probe_dec(pen(g_w->LeftEdge + (g_gzz ? g_w->BorderLeft : 0) + g_r[i].LeftEdge + g_r[i].Width - 1,
                          g_w->TopEdge + (g_gzz ? g_w->BorderTop : 0) + g_r[i].TopEdge + g_r[i].Height - 1));
        }
    probe_ch('\n');
    BeginRefresh(g_w);
    EndRefresh(g_w, TRUE);
}

static void request(WORD i, WORD x, WORD y)
{
    memset(&g_r[i], 0, sizeof(g_r[i]));
    gadget(&g_rg[i], 3, 3, 20, 12, 0, 0, NULL);
    g_rg[i].GadgetType |= GTYP_REQGADGET;
    g_r[i].LeftEdge = x;
    g_r[i].TopEdge = y;
    g_r[i].Width = 50;
    g_r[i].Height = 20;
    g_r[i].BackFill = 1;
    g_r[i].ReqGadget = &g_rg[i];
    Request(&g_r[i], g_w);
}

static struct Window *other(WORD x, WORD y, WORD w, WORD h, BOOL active)
{
    return OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_Borderless, TRUE, WA_Activate, active, TAG_END);
}

static struct TextAttr g_topaz = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
static struct IntuiText g_text = {0, 1, JAM2, 0, 1, &g_topaz, (UBYTE *)"Item", NULL};
static struct MenuItem g_item = {NULL, 0, 0, 140, 60, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &g_text, NULL, 0, NULL, 0};
static struct Menu g_menu = {NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &g_item};

/* the part of the title bar left of its gadget that was drawn */
static void title(void)
{
    WORD x, y, x0 = 999, x1 = -1;

    WaitBlit();
    for (y = 1; y < 9; y++)
        for (x = 0; x < 128; x++)
            if (pen(g_w->LeftEdge + x, g_w->TopEdge + y) != 3)
            {
                if (x < x0)
                    x0 = x;
                if (x > x1)
                    x1 = x;
            }
    probe_s("    title bar: columns "); probe_dec(x0); probe_s(" to "); probe_dec(x1); probe_ch('\n');
}

#define EVENT(what, action) do { fill(); action; look(what); } while (0)

static void run(const char *name, ULONG refresh, BOOL gzz)
{
    static char buffer[20];
    static WORD zoom[4] = {10, 20, 200, 90};
    WORD i;

    probe_s(name); probe_ch('\n');
    g_gzz = gzz;
    gadget(&g_g[PLAIN], 40, 24, 24, 12, 0, 0, &g_g[WIDE]);
    gadget(&g_g[WIDE], 40, 38, -150, 12, GFLG_RELWIDTH, 0, &g_g[LOWER]);
    gadget(&g_g[LOWER], -60, -35, 24, 12, GFLG_RELRIGHT | GFLG_RELBOTTOM, 0, &g_g[LEFT]);
    gadget(&g_g[LEFT], 2, 50, 12, 10, 0, GACT_LEFTBORDER, &g_g[RIGHT]);
    gadget(&g_g[RIGHT], -14, 24, 12, 10, GFLG_RELRIGHT, GACT_RIGHTBORDER, &g_g[TOP]);
    gadget(&g_g[TOP], 130, 1, 12, 10, 0, GACT_TOPBORDER, &g_g[STRAY]);
    gadget(&g_g[STRAY], -14, 40, 12, 10, GFLG_RELRIGHT, 0, NULL);
    if (gzz)
        g_g[LEFT].GadgetType |= GTYP_GZZGADGET, g_g[RIGHT].GadgetType |= GTYP_GZZGADGET, g_g[TOP].GadgetType |= GTYP_GZZGADGET, g_g[STRAY].GadgetType |= GTYP_GZZGADGET;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, 220, WA_Height, 110,
                         WA_MinWidth, 100, WA_MinHeight, 60, WA_MaxWidth, 300, WA_MaxHeight, 180,
                         WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_SizeGadget, TRUE,
                         WA_Zoom, zoom, WA_Title, "A", WA_Activate, TRUE, refresh, TRUE, WA_GimmeZeroZero, gzz,
                         WA_IDCMP, IDCMP_REFRESHWINDOW, WA_Gadgets, g_g, TAG_END);
    look("opened");
    EVENT("SetWindowTitles", SetWindowTitles(g_w, (UBYTE *)"B", (UBYTE *)-1));
    title();
    EVENT("a long one", SetWindowTitles(g_w, (UBYTE *)"Longer title", (UBYTE *)-1));
    title();
    EVENT("SetWindowTitles", SetWindowTitles(g_w, (UBYTE *)"B", (UBYTE *)-1));
    title();
    strcpy(buffer, "The buffer");
    EVENT("a buffer", SetWindowTitles(g_w, (UBYTE *)buffer, (UBYTE *)-1));
    title();
    strcpy(buffer, "C");
    EVENT("the same buffer, shorter", SetWindowTitles(g_w, (UBYTE *)buffer, (UBYTE *)-1));
    title();
    EVENT("no title", SetWindowTitles(g_w, NULL, (UBYTE *)-1));
    title();
    EVENT("too long", SetWindowTitles(g_w, (UBYTE *)"A title that does not fit into the bar", (UBYTE *)-1));
    title();
    SetWindowTitles(g_w, (UBYTE *)"D", (UBYTE *)-1);
    EVENT("RefreshWindowFrame", RefreshWindowFrame(g_w));
    EVENT("deactivated", g_o = other(260, 150, 40, 30, TRUE));
    EVENT("activated", ActivateWindow(g_w));
    CloseWindow(g_o);
    EVENT("MoveWindow", MoveWindow(g_w, 5, 5));
    EVENT("SizeWindow larger", SizeWindow(g_w, 20, 10));
    EVENT("SizeWindow smaller", SizeWindow(g_w, -20, -10));
    EVENT("SizeWindow wider", SizeWindow(g_w, 20, 0));
    EVENT("SizeWindow higher", SizeWindow(g_w, 0, 10));
    EVENT("ChangeWindowBox", ChangeWindowBox(g_w, 0, 12, 220, 110));
    EVENT("ZipWindow", ZipWindow(g_w));
    EVENT("ZipWindow back", ZipWindow(g_w));
    ChangeWindowBox(g_w, 0, 12, 220, 110);
    Delay(4);
    BeginRefresh(g_w);
    EndRefresh(g_w, TRUE);
    EVENT("covered", g_o = other(0, 12, 300, 160, FALSE));
    EVENT("uncovered", CloseWindow(g_o));
    EVENT("half covered", g_o = other(50, 12, 250, 160, FALSE));
    EVENT("WindowToFront", WindowToFront(g_w));
    EVENT("WindowToBack", WindowToBack(g_w));
    EVENT("uncovered", CloseWindow(g_o));
    SetMenuStrip(g_w, &g_menu);
    fill();
    point(20, 3);
    event(IECLASS_RAWMOUSE, 0, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE, NULL);
    Delay(4);
    event(IECLASS_RAWMOUSE, 0, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    look("menus shown");
    ClearMenuStrip(g_w);
    EVENT("ScreenToBack", ScreenToBack(g_s));
    EVENT("ScreenToFront", ScreenToFront(g_s));
    EVENT("MoveScreen", MoveScreen(g_s, 0, 20));
    EVENT("MoveScreen back", MoveScreen(g_s, 0, -20));
    EVENT("Request beside them", request(0, 130, 40));
    EVENT("Request over that", request(1, 140, 45));
    EVENT("MoveWindow", MoveWindow(g_w, 15, 5));
    g_o = other(50, 12, 250, 160, FALSE);
    EVENT("WindowToFront", WindowToFront(g_w));
    EVENT("WindowToBack", WindowToBack(g_w));
    EVENT("MoveWindowInFrontOf", MoveWindowInFrontOf(g_w, g_o));
    CloseWindow(g_o);
    EVENT("SizeWindow", SizeWindow(g_w, 10, 10));
    EVENT("ChangeWindowBox", ChangeWindowBox(g_w, 25, 25, 220, 110));
    EVENT("RefreshWindowFrame", RefreshWindowFrame(g_w));
    EVENT("EndRequest", EndRequest(&g_r[1], g_w));
    EVENT("EndRequest", EndRequest(&g_r[0], g_w));
    EVENT("Request over them", request(0, 38, 22));
    EVENT("EndRequest", EndRequest(&g_r[0], g_w));
    request(0, 130, 40);
    request(1, 38, 22);
    EVENT("EndRequest, the older one", EndRequest(&g_r[0], g_w));
    EVENT("covered", g_o = other(0, 0, 300, 180, FALSE));
    EVENT("uncovered", CloseWindow(g_o));
    EndRequest(&g_r[1], g_w);
    for (i = 0; i < 2; i++)
        g_r[i].Flags = 0;
    CloseWindow(g_w);
}

#ifndef RUNS            /* gadredrawsimple.c and gadredrawgzz.c have others */
#define RUNS run("smart refresh", WA_SmartRefresh, FALSE);
#endif

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq || OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", TAG_END);
    probe_s("gadgets:");
    for (i = 0; i < GADGETS; i++)
    {
        probe_ch(' ');
        probe_s(g_names[i]);
    }
    probe_ch('\n');
    RUNS
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
