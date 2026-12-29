/*
 * Probe (Task S12g): gadgets in the borders whose pictures reach the window's
 * first or last column or row.  Printed: for each border three pens, from the
 * window's edge inwards, in the middle of the gadget, after each way in which
 * the frame is drawn anew.  The gadgets are all pen 3 (left, top) or pen 0
 * (right, bottom); the frame's own edges are pen 2 (left, top) and pen 1.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"
#include "ptrevent.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *g_s;
static struct Window *g_w, *g_o, *g_n;
enum { LEFT, TOP, RIGHT, BOTTOM, GADGETS };
static struct Image g_image[GADGETS];
static struct Gadget g_g[GADGETS];

static void look(const char *what)
{
    struct RastPort *rp = &g_s->RastPort;
    WORD i, x, y, x1, y1;

    Delay(4);       /* also until SizeWindow() and MoveWindow() are done */
    WaitBlit();
    x = g_w->LeftEdge;
    y = g_w->TopEdge;
    x1 = x + g_w->Width - 1;
    y1 = y + g_w->Height - 1;
    probe_s("  "); probe_s(what); probe_s(g_w->Flags & WFLG_WINDOWACTIVE ? ", active: left " : ", inactive: left ");
    for (i = 0; i < 3; i++)
        probe_dec(ReadPixel(rp, x + i, y + 60));
    probe_s(" top ");
    for (i = 0; i < 3; i++)
        probe_dec(ReadPixel(rp, x + 150, y + i));
    probe_s(" right ");
    for (i = 0; i < 3; i++)
        probe_dec(ReadPixel(rp, x1 - i, y + 60));
    probe_s(" bottom ");
    for (i = 0; i < 3; i++)
        probe_dec(ReadPixel(rp, x + 150, y1 - i));
    probe_s("\n");
}

/* a gadget of one pen from the window's edge on */
static void gadget(WORD i, WORD x, WORD y, WORD width, WORD height, UBYTE pen, UWORD flags, UWORD border)
{
    memset(&g_image[i], 0, sizeof(g_image[i]));
    g_image[i].Width = width;
    g_image[i].Height = height;
    g_image[i].PlaneOnOff = pen;
    memset(&g_g[i], 0, sizeof(g_g[i]));
    g_g[i].LeftEdge = x;
    g_g[i].TopEdge = y;
    g_g[i].Width = width;
    g_g[i].Height = height;
    g_g[i].Flags = GFLG_GADGHNONE | GFLG_GADGIMAGE | flags;
    g_g[i].Activation = border | GACT_IMMEDIATE;
    g_g[i].GadgetType = GTYP_BOOLGADGET;
    g_g[i].GadgetRender = &g_image[i];
    g_g[i].NextGadget = i + 1 < GADGETS ? &g_g[i + 1] : NULL;
}

static struct Window *window(WORD x, WORD y, WORD w, WORD h, ULONG flags, struct Gadget *gad)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_Flags, flags | WFLG_DRAGBAR | WFLG_DEPTHGADGET, WA_Gadgets, (ULONG)gad,
                          WA_IDCMP, 0, WA_Title, (ULONG)"w", TAG_DONE);
}

static void click(struct Window *on, const char *what)
{
    w = on;
    go(30, on->Height / 2);
    button(TRUE);
    button(FALSE);
    look(what);
}

/* the ways in which the frame is drawn anew */
static void frames(void)
{
    click(g_o, "click on another one");
    click(g_w, "click");
    g_n = window(400, 100, 100, 60, WFLG_SMART_REFRESH | WFLG_ACTIVATE, NULL);
    look("active window opened beside it");
    ActivateWindow(g_w);
    look("ActivateWindow()");
    ActivateWindow(g_n);
    look("ActivateWindow() of that one");
    CloseWindow(g_n);
    look("that one closed");
    ActivateWindow(g_w);
    look("ActivateWindow()");
    g_n = window(60, 50, 100, 60, WFLG_SMART_REFRESH | WFLG_ACTIVATE, NULL);
    look("active window opened over it");
    click(g_w, "click");
    ActivateWindow(g_n);
    CloseWindow(g_n);
    look("that one closed");
    ActivateWindow(g_w);
    look("ActivateWindow()");
    g_n = window(260, 40, 100, 90, WFLG_SMART_REFRESH | WFLG_ACTIVATE, NULL);
    CloseWindow(g_n);
    look("active window opened over the edge and closed");
    click(g_w, "click");
    RefreshGList(&g_g[0], g_w, NULL, GADGETS);
    look("RefreshGList()");
    SetWindowTitles(g_w, (STRPTR)"title", (STRPTR)~0);
    look("SetWindowTitles()");
    ActivateWindow(g_o);
    SetWindowTitles(g_w, (STRPTR)"other", (STRPTR)~0);
    look("SetWindowTitles()");
    RefreshWindowFrame(g_w);
    look("RefreshWindowFrame()");
    ActivateWindow(g_w);
    RefreshWindowFrame(g_w);
    look("RefreshWindowFrame()");
}

static void run(const char *name, ULONG flags)
{
    WORD i;

    probe_s("-- "); probe_s(name); probe_s("\n");
    gadget(LEFT, 0, 50, 3, 20, 3, 0, GACT_LEFTBORDER);
    gadget(TOP, 140, 0, 20, 4, 3, 0, GACT_TOPBORDER);
    gadget(RIGHT, -3, 50, 4, 20, 0, GFLG_RELRIGHT, GACT_RIGHTBORDER);
    gadget(BOTTOM, 140, -1, 20, 2, 0, GFLG_RELBOTTOM, GACT_BOTTOMBORDER);
    for (i = 0; i < GADGETS && (flags & WFLG_GIMMEZEROZERO); i++)
        g_g[i].GadgetType |= GTYP_GZZGADGET;
    g_w = window(20, 20, 300, 120, flags | WFLG_SIZEGADGET | WFLG_SIZEBRIGHT | WFLG_ACTIVATE, &g_g[0]);
    g_o = window(400, 20, 100, 60, WFLG_SMART_REFRESH, NULL);
    look("opened");
    ActivateWindow(g_o);
    look("ActivateWindow() of another one");
    ActivateWindow(g_w);
    look("ActivateWindow()");
    if (!(flags & WFLG_BORDERLESS))     /* there is no frame: the short way */
        frames();
    SizeWindow(g_w, 20, 10);
    look("SizeWindow() larger");
    SizeWindow(g_w, -20, -10);
    look("SizeWindow() smaller");
    ActivateWindow(g_o);
    SizeWindow(g_w, 20, 0);
    look("SizeWindow() wider");
    SizeWindow(g_w, -20, 0);
    look("SizeWindow() narrower");
    MoveWindow(g_w, 5, 5);
    look("MoveWindow()");
    CloseWindow(g_o);
    CloseWindow(g_w);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*inp));
    if (!IntuitionBase || !GfxBase || !inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, PAL_MONITOR_ID | HIRES_KEY,
                         SA_Pens, (ULONG)"\xff\xff", SA_Title, (ULONG)"probe", TAG_DONE);
    if (!g_s)
        return 20;
    run("smart refresh", WFLG_SMART_REFRESH);
    run("smart refresh, GimmeZeroZero", WFLG_SMART_REFRESH | WFLG_GIMMEZEROZERO);
    run("simple refresh", WFLG_SIMPLE_REFRESH);
    run("simple refresh, GimmeZeroZero", WFLG_SIMPLE_REFRESH | WFLG_GIMMEZEROZERO);
    run("smart refresh, borderless", WFLG_SMART_REFRESH | WFLG_BORDERLESS);
    run("simple refresh, borderless", WFLG_SIMPLE_REFRESH | WFLG_BORDERLESS);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
