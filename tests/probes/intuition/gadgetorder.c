/*
 * Probe: which gadget is on top where gadgets of the border overlap system
 * gadgets, and these each other.  A gadget with a plain image in pen 3 covers a
 * part of the zoom, the depth and the size gadget; rows of pens through them are
 * printed.  (PageStream 2's right arrow and the size gadget share a column.)
 * rdd: original look (prints the system gadgets, pixel by pixel)
 * rdd: the look is in (?<=title bar )\d+|(?<=size gadget )\d+
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static struct Screen *g_s;
static struct Window *g_w, *g_o;
static struct Image g_plain = {0, 0, 6, 6, 0, NULL, 0, 3, NULL};
static struct Gadget g_g[3];

static UBYTE pen(WORD x, WORD y)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    LONG at = (LONG)(y + g_w->TopEdge) * bm->BytesPerRow + ((x + g_w->LeftEdge) >> 3);
    UBYTE bit = 0x80 >> ((x + g_w->LeftEdge) & 7);

    return (bm->Planes[0][at] & bit ? 1 : 0) | (bm->Planes[1][at] & bit ? 2 : 0);
}

static void row(const char *what, WORD x0, WORD x1, WORD y)
{
    WORD x;

    probe_s(what);
    for (x = x0; x <= x1; x++)
        probe_ch('0' + pen(x, y));
}

static void look(const char *what)
{
    WORD w = g_w->Width, h = g_w->Height;

    Delay(4);
    WaitBlit();
    probe_s("  "); probe_s(what);
    row(": title bar ", w - 56, w - 1, 4);
    row(", size gadget ", w - 26, w - 1, h - 6);
    probe_ch('\n');
}

static void gadget(WORD i, WORD x, WORD y, UWORD flags, UWORD activation, BOOL gzz)
{
    memset(&g_g[i], 0, sizeof(g_g[i]));
    g_g[i].LeftEdge = x;
    g_g[i].TopEdge = y;
    g_g[i].Width = 6;
    g_g[i].Height = 6;
    g_g[i].Flags = GFLG_GADGHNONE | GFLG_GADGIMAGE | flags;
    g_g[i].Activation = activation;
    g_g[i].GadgetType = GTYP_BOOLGADGET | (gzz ? GTYP_GZZGADGET : 0);
    g_g[i].GadgetRender = &g_plain;
    g_g[i].NextGadget = i < 2 ? &g_g[i + 1] : NULL;
}

static void run(BOOL gzz)
{
    probe_s(gzz ? "GimmeZeroZero window\n" : "plain window\n");
    gadget(0, -45, 2, GFLG_RELRIGHT, GACT_TOPBORDER, gzz);
    gadget(1, -10, 2, GFLG_RELRIGHT, GACT_TOPBORDER, gzz);
    gadget(2, -20, -8, GFLG_RELRIGHT | GFLG_RELBOTTOM, GACT_BOTTOMBORDER, gzz);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, 200, WA_Height, 80,
                         WA_MinWidth, 100, WA_MinHeight, 40, WA_MaxWidth, 300, WA_MaxHeight, 180,
                         WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_SizeGadget, TRUE,
                         WA_SizeBBottom, TRUE, WA_Title, "T", WA_Activate, TRUE, WA_GimmeZeroZero, gzz,
                         WA_Gadgets, g_g, TAG_END);
    if (!g_w)
        return;
    look("opened");
    RefreshGList(g_g, g_w, NULL, 3);
    look("RefreshGList of the program's");
    SetWindowTitles(g_w, (UBYTE *)"U", (UBYTE *)-1);
    look("SetWindowTitles");
    RefreshWindowFrame(g_w);
    look("RefreshWindowFrame");
    RefreshGList(g_g, g_w, NULL, 3);
    ActivateWindow(g_o);
    look("deactivated");
    RefreshGList(g_g, g_w, NULL, 3);
    ActivateWindow(g_w);
    look("activated");
    RefreshGList(g_w->FirstGadget, g_w, NULL, -1);
    look("RefreshGList of all");
    CloseWindow(g_w);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Title, "S", TAG_END);
    if (!g_s)
        return 20;
    g_o = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 400, WA_Top, 150, WA_Width, 40, WA_Height, 30,
                         WA_Borderless, TRUE, WA_Activate, FALSE, TAG_END);
    if (!g_o)
        return 20;
    run(FALSE);
    run(TRUE);
    CloseWindow(g_o);
    CloseScreen(g_s);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
