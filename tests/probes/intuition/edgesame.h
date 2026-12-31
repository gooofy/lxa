/*
 * edgesame.h - for the probes edgesame, edgesameold and edgesametwo (Phase 294): does a
 * window look the same when it opens, after each of its system gadgets
 * was pressed and released, and after it was inactive and active again?  The window's outer edge
 * lies above its gadgets (probe edgegad) until one is drawn alone.  While a gadget is held,
 * nothing outside of its box may change.  And the same with the screen's depth gadget.
 */
#ifndef LXA_EDGESAME_H
#define LXA_EDGESAME_H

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

#define W 192               /* ReadPixelLine8() writes 16 pixels at a time */
#define H 40

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *g_s;
static struct Window *g_a, *g_b;
static UBYTE g_active[W * H], g_inactive[W * H], g_now[W * H];
static struct RastPort g_temp;

static void take(UBYTE *to)
{
    WORD y;

    WaitBlit();
    for (y = 0; y < H; y++)
        ReadPixelLine8(&g_s->RastPort, g_a->LeftEdge, g_a->TopEdge + y, W, to + y * W, &g_temp);
}

/* where the window differs from `was', but for the box of `without' */
static void same(const char *what, const UBYTE *was, const struct Gadget *without)
{
    WORD x, y, l = 0, t = 0, r = 0, b = 0, n = 0;

    take(g_now);
    if (without) {
        l = without->LeftEdge + (without->Flags & GFLG_RELRIGHT ? W - 1 : 0);
        t = without->TopEdge + (without->Flags & GFLG_RELBOTTOM ? H - 1 : 0);
        r = l + without->Width;
        b = t + without->Height;
    }
    probe_s("  "); probe_s(what); probe_s(":");
    for (y = 0; y < H; y++)
        for (x = memcmp(&g_now[y * W], &was[y * W], W) ? 0 : W; x < W; x++)
            if (g_now[y * W + x] != was[y * W + x] && !(x >= l && x < r && y >= t && y < b) && n++ < 12) {
                probe_ch(' ');
                probe_dec(x); probe_ch(','); probe_dec(y); probe_ch(' ');
                probe_dec(was[y * W + x]); probe_ch('>'); probe_dec(g_now[y * W + x]);
            }
    if (n)
        probe_s(" pixels "), probe_dec(n);
    else
        probe_s(" the same");
    probe_ch('\n');
}

static const char *name(const struct Gadget *g)
{
    switch (g->GadgetType & GTYP_SYSTYPEMASK) {
    case GTYP_SIZING: return "size";
    case GTYP_WDEPTH: return "depth";
    case GTYP_WZOOM: return "zoom";
    case GTYP_CLOSE: return "close";
    }
    return NULL;
}

/* press g and let the button go beside it, or at once for the size gadget, which draws a frame
 * while it is held */
static void press(const struct Gadget *g)
{
    WORD x = g->LeftEdge + (g->Flags & GFLG_RELRIGHT ? W - 1 : 0) + g->Width / 2;
    WORD y = g->TopEdge + (g->Flags & GFLG_RELBOTTOM ? H - 1 : 0) + g->Height / 2;

    w = g_a;
    go(x, y);
    button(TRUE);
    if ((g->GadgetType & GTYP_SYSTYPEMASK) != GTYP_SIZING) {
        same("held", g_active, g);
        go(W / 2, H / 2);
    }
    button(FALSE);
    same("released", g_active, NULL);
}

static struct Window *window(WORD x, WORD y, WORD w, WORD h, ULONG flags)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_Flags, flags | WFLG_SMART_REFRESH | WFLG_DRAGBAR, WA_IDCMP, 0,
                          WA_MinWidth, 60, WA_MinHeight, 25, WA_MaxWidth, 300, WA_MaxHeight, 100,
                          WA_Zoom, (ULONG)"\0\0\0\0\0\144\0\40", WA_Title, (ULONG)"w", TAG_DONE);
}

/* only: this gadget and no other */
static void windows(ULONG flags, UWORD only)
{
    struct Gadget *g;

    g_b = window(210, 20, 100, 40, WFLG_ACTIVATE);
    g_a = window(10, 20, W, H, flags);
    if (!g_a || !g_b)
        return;
    Delay(3);
    take(g_inactive);
    ActivateWindow(g_a);
    Delay(3);
    take(g_active);
    for (g = g_a->FirstGadget; g; g = g->NextGadget)
        if (name(g) && (!only || (g->GadgetType & GTYP_SYSTYPEMASK) == only)) {
            probe_s(" "); probe_s(name(g)); probe_ch('\n');
            press(g);
            ActivateWindow(g_b);
            Delay(3);
            same("inactive", g_inactive, NULL);
            press(g);           /* it activates the window, too */
        }
    if (only)
        goto done;
    RefreshWindowFrame(g_a);
    Delay(1);
    same("RefreshWindowFrame()", g_active, NULL);
    ActivateWindow(g_b);
    Delay(3);
    ActivateWindow(g_a);
    Delay(3);
    same("active again", g_active, NULL);
    CloseWindow(g_a);
    g_a = window(10, 20, W, H, flags | WFLG_ACTIVATE);
    Delay(3);
    same("opened as the active one", g_active, NULL);
done:
    CloseWindow(g_a);
    CloseWindow(g_b);
}

/* the screen's depth gadget, with the window's functions: a window without borders below it */
static void bar(void)
{
    struct Gadget g;

    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, g_s->Width - W, WA_Top, 0, WA_Width, W, WA_Height, H,
                         WA_Flags, WFLG_BACKDROP | WFLG_BORDERLESS | WFLG_ACTIVATE, WA_IDCMP, 0, TAG_DONE);
    if (!g_a)
        return;
    probe_s(" screen\n");
    g = *g_s->FirstGadget;
    while ((g.GadgetType & GTYP_SYSTYPEMASK) != GTYP_SDEPTH && g.NextGadget)
        g = *g.NextGadget;
    ShowTitle(g_s, TRUE);
    Delay(3);
    take(g_active);
    press(&g);
    CloseWindow(g_a);
}

static void screen(const char *what, ULONG mode, WORD width, WORD depth, BOOL newlook)
{
    static const UWORD pens[] = { (UWORD)~0 };

    P_SECTION(what);
    g_s = OpenScreenTags(NULL, SA_Width, width, SA_Height, 200, SA_Depth, depth, SA_DisplayID, PAL_MONITOR_ID | mode,
                         newlook ? SA_Pens : TAG_IGNORE, (ULONG)pens, SA_Title, (ULONG)"probe", TAG_DONE);
    if (!g_s)
        return;
    InitRastPort(&g_temp);
    g_temp.BitMap = AllocBitMap(W + 16, 1, depth, 0, NULL);
    if (g_temp.BitMap) {
        windows(WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_SIZEGADGET, 0);
        windows(WFLG_DEPTHGADGET | WFLG_SIZEGADGET | WFLG_SIZEBRIGHT, GTYP_SIZING);
        windows(WFLG_HASZOOM, GTYP_WZOOM);          /* it is at the window's edge then */
        bar();
        WaitBlit();
        FreeBitMap(g_temp.BitMap);
    }
    CloseScreen(g_s);
}

static int run(const char *what, WORD depth, BOOL newlook)
{
    struct MsgPort *port = CreateMsgPort();

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*inp));
    if (!IntuitionBase || !GfxBase || !inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    screen(what, HIRES_KEY, 640, depth, newlook);
    screen("the same, lores", LORES_KEY, 320, depth, newlook);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}

#endif
