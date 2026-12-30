/*
 * clipprobe.h - for the probes about a window whose program has a clip region in
 * its layer and Intuition drawing in it (Task S20): the window with a gadget of
 * its own class, and the pixels changed inside and outside of what another window
 * covered.
 */
#ifndef LXA_CLIPPROBE_H
#define LXA_CLIPPROBE_H

#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/classes.h>
#include <intuition/cghooks.h>
#include <intuition/gadgetclass.h>
#include <graphics/regions.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *LayersBase = NULL;

#define W 200
#define H 100

static const struct Rectangle g_in = {10, 15, 150, 80}, g_other = {20, 20, 90, 60};
static const struct Rectangle g_damage = {50, 30, 129, 69};     /* in the window */

static struct Screen *g_s;
static struct Window *g_w;
static Class *g_class;
static struct Region *g_region, *g_region2;
static struct Gadget g_bool, *g_cust;
static UBYTE g_pen;                     /* the class draws in it */
static UBYTE g_before[H][W], g_now[H][W];

static WORD g_xy[] = {0, 0, 59, 0, 59, 19, 0, 19, 0, 0};
static struct Border g_border = {0, 0, 1, 0, JAM1, 5, g_xy, NULL};
static struct IntuiText g_text = {1, 0, JAM2, 2, 2, NULL, (UBYTE *)"Text", NULL};

static char g_seen[300];

static void add(const char *s)
{
    if (strlen(g_seen) + strlen(s) < sizeof(g_seen))
        strcat(g_seen, s);
}

static const char *region_name(const struct Region *r)
{
    return !r ? "none" : r == g_region ? "the program's" : r == g_region2 ? "the class's" : "another";
}

static void see(const char *what, struct Layer *l)
{
    add(what);
    add(region_name(l->ClipRegion));
    add(l->Flags & LAYERUPDATING ? "/updating" : "/no update");
}

static void paint(struct RastPort *rp, const struct Gadget *g)
{
    SetDrMd(rp, JAM1);
    SetAPen(rp, g_pen);
    RectFill(rp, g->LeftEdge, g->TopEdge, g->LeftEdge + g->Width - 1, g->TopEdge + g->Height - 1);
}

static void render(struct RastPort *rp, struct Gadget *g);       /* the class's GM_RENDER */
static BOOL other_method(struct Gadget *g, Msg m, ULONG *result);       /* TRUE: it was one of the probe's */

ULONG dispatch(Class *cl __asm("a0"), Object *o __asm("a2"), Msg m __asm("a1"))
{
    ULONG result = 0;

    if (m->MethodID == GM_HITTEST)
        return 0;
    if (m->MethodID == GM_RENDER)
    {
        render(((struct gpRender *)m)->gpr_RPort, (struct Gadget *)o);
        return 1;
    }
    if (other_method((struct Gadget *)o, m, &result))
        return result;
    return DoSuperMethodA(cl, o, m);
}

/* the window's pixels, straight from the screen's planes */
static void grab_to(UBYTE to[H][W])
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    WORD x, y;

    WaitBlit();
    for (y = 0; y < H; y++)
    {
        const UBYTE *p0 = bm->Planes[0] + (LONG)(y + g_w->TopEdge) * bm->BytesPerRow;
        const UBYTE *p1 = bm->Planes[1] + (LONG)(y + g_w->TopEdge) * bm->BytesPerRow;

        for (x = 0; x < W; x++)
        {
            WORD at = x + g_w->LeftEdge;
            UBYTE bit = 0x80 >> (at & 7);

            to[y][x] = (p0[at >> 3] & bit ? 1 : 0) | (p1[at >> 3] & bit ? 2 : 0);
        }
    }
}

static void grab(void)
{
    grab_to(g_before);
}

/* changed since grab() */
static void diff(const char *what)
{
    LONG in = 0, out = 0;
    WORD x, y;

    grab_to(g_now);
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            if (g_before[y][x] != g_now[y][x])
            {
                if (x >= g_damage.MinX && x <= g_damage.MaxX && y >= g_damage.MinY && y <= g_damage.MaxY)
                    in++;
                else
                    out++;
            }
    probe_s("  "); probe_s(what);
    probe_s(": inside "); probe_dec(in);
    probe_s(", outside "); probe_dec(out);
    probe_ch('\n');
    if (g_seen[0])
    {
        probe_s("   the class saw:"); probe_s(g_seen); probe_ch('\n');
        g_seen[0] = 0;
    }
}

static void fill(UBYTE mode, UBYTE pen)
{
    SetDrMd(g_w->RPort, mode);
    SetAPen(g_w->RPort, pen);
    RectFill(g_w->RPort, 0, 0, W - 1, H - 1);
}

static void open_window(BOOL smart, BOOL gzz)
{
    g_pen = 2;
    memset(&g_bool, 0, sizeof(g_bool));
    g_bool.LeftEdge = 20;
    g_bool.TopEdge = 20;
    g_bool.Width = 60;
    g_bool.Height = 20;
    g_bool.Flags = GFLG_GADGHNONE;
    g_bool.GadgetType = GTYP_BOOLGADGET;
    g_bool.GadgetRender = &g_border;
    g_bool.GadgetText = &g_text;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 10, WA_Top, 20, WA_Width, W, WA_Height, H,
                         WA_Title, "Title", WA_GimmeZeroZero, gzz, WA_CloseGadget, TRUE, WA_DepthGadget, TRUE,
                         smart ? WA_SmartRefresh : WA_SimpleRefresh, TRUE, WA_Activate, TRUE, TAG_DONE);
    g_cust = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 100, GA_Top, 20, GA_Width, 40, GA_Height, 30, TAG_DONE);
    AddGList(g_w, &g_bool, -1, 1, NULL);
    AddGList(g_w, g_cust, -1, 1, NULL);
    Delay(5);
    fill(JAM1, 3);
    g_region = NewRegion();
    OrRectRegion(g_region, (struct Rectangle *)&g_in);
    g_region2 = NewRegion();
    OrRectRegion(g_region2, (struct Rectangle *)&g_other);
    InstallClipRegion(g_w->RPort->Layer, g_region);
    g_seen[0] = 0;
    g_pen = 1;
}

static void close_window(void)
{
    InstallClipRegion(g_w->RPort->Layer, NULL);
    DisposeRegion(g_region);
    DisposeRegion(g_region2);
    RemoveGList(g_w, g_cust, 1);
    RemoveGList(g_w, &g_bool, 1);
    DisposeObject((Object *)g_cust);
    CloseWindow(g_w);
}

/* over the damaged rectangle */
static struct Window *cover(void)
{
    struct Window *c = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 10 + g_damage.MinX, WA_Top, 20 + g_damage.MinY,
                                      WA_Width, 80, WA_Height, 40, WA_Borderless, TRUE, WA_SmartRefresh, TRUE,
                                      WA_Activate, FALSE, TAG_DONE);

    Delay(10);
    return c;
}

static void head(const char *a, const char *b)
{
    probe_s("-- "); probe_s(a); probe_s(", "); probe_s(b); probe_ch('\n');
}

static BOOL start(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    LayersBase = OpenLibrary("layers.library", 39);
    if (!IntuitionBase || !GfxBase || !LayersBase)
        return FALSE;
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", TAG_END);
    g_class = MakeClass(NULL, "gadgetclass", NULL, 0, 0);
    if (!g_s || !g_class)
        return FALSE;
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    return TRUE;
}

static void stop(void)
{
    FreeClass(g_class);
    CloseScreen(g_s);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
}

#endif
