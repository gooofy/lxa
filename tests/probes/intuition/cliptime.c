/*
 * Probe (Task S20): Intuition draws gadgets as if the program's clip region was
 * not there, and that must not cost much: at most twice the time that it takes
 * without one.  3.1 needs a fifth more, and two fifths where the window is partly
 * covered.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/regions.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *LayersBase = NULL;

#define GADGETS 20
#define ROUNDS 10
#define LIMIT 2

static struct Gadget g_g[GADGETS];
static WORD g_xy[] = {0, 0, 59, 0, 59, 19, 0, 19, 0, 0};
static struct Border g_border = {0, 0, 1, 0, JAM1, 5, g_xy, NULL};

/* 1/50 s for all rounds */
static LONG draw(struct Window *w)
{
    struct DateStamp a, b;
    WORD i;

    Delay(5);
    DateStamp(&a);
    for (i = 0; i < ROUNDS; i++)
        RefreshGList(g_g, w, NULL, GADGETS);
    DateStamp(&b);
    return (b.ds_Days - a.ds_Days) * 1440 * 3000 + (b.ds_Minute - a.ds_Minute) * 3000 + b.ds_Tick - a.ds_Tick;
}

static void compare(const char *label, struct Window *w, struct Region *region)
{
    LONG without, with;

    without = draw(w);
    InstallClipRegion(w->RPort->Layer, region);
    with = draw(w);
    InstallClipRegion(w->RPort->Layer, NULL);
    probe_s(label);
    if (with <= LIMIT * without + 1)
        probe_s(": within the limit\n");
    else
    {
        probe_s(": too slow, "); probe_dec(with);
        probe_s(" ticks, without a region "); probe_dec(without); probe_ch('\n');
    }
}

int main(void)
{
    struct Screen *s;
    struct Window *w, *c;
    struct Region *r;
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    LayersBase = OpenLibrary("layers.library", 37);
    if (!IntuitionBase || !GfxBase || !LayersBase)
        return 20;
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 4, SA_DisplayID, 0x8000, SA_Title, "S", TAG_END);
    for (i = 0; i < GADGETS; i++)
    {
        g_g[i].NextGadget = i < GADGETS - 1 ? &g_g[i + 1] : NULL;
        g_g[i].LeftEdge = 20 + i % 5 * 80;
        g_g[i].TopEdge = 20 + i / 5 * 30;
        g_g[i].Width = 60;
        g_g[i].Height = 20;
        g_g[i].Flags = GFLG_GADGHNONE;
        g_g[i].GadgetType = GTYP_BOOLGADGET;
        g_g[i].GadgetRender = &g_border;
    }
    w = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Top, 11, WA_Width, 640, WA_Height, 245, WA_Title, "T",
                       WA_SmartRefresh, TRUE, WA_Activate, TRUE, TAG_DONE);
    r = NewRegion();
    if (!w || !r)
        return 20;
    AddGList(w, g_g, -1, -1, NULL);
    for (i = 0; i < 4; i++)
    {
        struct Rectangle q;

        q.MinX = 10 + i * 100;
        q.MinY = 15 + i * 20;
        q.MaxX = 80 + i * 100;
        q.MaxY = 60 + i * 20;
        OrRectRegion(r, &q);
    }
    compare("free", w, r);
    c = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 300, WA_Top, 100, WA_Width, 200, WA_Height, 100,
                       WA_SmartRefresh, TRUE, WA_Activate, FALSE, TAG_DONE);
    compare("partly covered", w, r);
    CloseWindow(c);
    CloseWindow(w);
    DisposeRegion(r);
    CloseScreen(s);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
