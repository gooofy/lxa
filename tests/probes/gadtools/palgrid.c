/*
 * Probe (Task S12b): into how many columns and rows PALETTE_KIND puts its
 * colours, by size, number of colours and the shape of the screen's pixels.
 * All colours are pen 3 (GTPA_ColorTable), so the boxes can be counted.
 * Found with AmiBlitz 3's example gtpalette.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

static struct Screen *g_scr;
static struct Window *g_win;
static struct TextAttr g_topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
static UBYTE g_table[256];

/* runs of pen 3 in a line or column */
static WORD runs(WORD x, WORD y, WORD dx, WORD dy, WORD n)
{
    WORD r = 0, last = 0, p;

    while (n--)
    {
        p = ReadPixel(g_win->RPort, x, y) == 3;
        if (p && !last)
            r++;
        last = p;
        x += dx;
        y += dy;
    }
    return r;
}

static void grid(WORD w, WORD h, struct TagItem *tags)
{
    struct NewGadget ng = { 0, 0, w, h, NULL, NULL, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;
    WORD x, y, i;

    ng.ng_LeftEdge = 10;
    ng.ng_TopEdge = 14;
    ng.ng_VisualInfo = GetVisualInfoA(g_scr, NULL);
    ng.ng_TextAttr = &g_topaz;
    g = CreateContext(&list);
    g = CreateGadgetA(PALETTE_KIND, g, &ng, tags);
    probe_ch(' ');
    if (!g)
        probe_s("none");
    else
    {
        SetRast(g_win->RPort, 0);
        AddGList(g_win, list, -1, -1, NULL);
        RefreshGList(list, g_win, NULL, -1);
        /* a pixel of the first box, from its right lower corner */
        for (i = 0, x = y = -1; i < 40 && x < 0; i++)
        {
            WORD k;

            for (k = 0; k <= i; k++)
                if (ReadPixel(g_win->RPort, g->LeftEdge + 2 + k, g->TopEdge + 2 + i - k) == 3)
                {
                    x = g->LeftEdge + 2 + k;
                    y = g->TopEdge + 2 + i - k;
                    break;
                }
        }
        if (x < 0)
            probe_s("0");
        else
        {
            probe_dec(runs(g->LeftEdge, y + 1, 1, 0, g->Width));
            probe_ch('x');
            probe_dec(runs(x + 1, g->TopEdge, 0, 1, g->Height));
        }
        probe_ch('/');
        probe_dec(g->Width);
        probe_ch(',');
        probe_dec(g->Height);
        RemoveGList(g_win, list, -1);
    }
    FreeGadgets(list);
    FreeVisualInfo(ng.ng_VisualInfo);
}

static void sizes(ULONG tag, const UBYTE *vals)
{
    static const UBYTE ws[] = { 40, 75, 100, 150, 220, 0 }, hs[] = { 12, 20, 30, 50, 90, 0 };
    WORD v, w, h;

    for (v = 0; vals[v]; v++)
        for (h = 0; hs[h]; h++)
        {
            struct TagItem t[] = { { tag, vals[v] }, { GTPA_ColorTable, (ULONG)g_table }, { GTPA_Color, 200 }, { TAG_END, 0 } };

            probe_dec(vals[v]); probe_s(" h "); probe_dec(hs[h]); probe_ch(':');
            for (w = 0; ws[w]; w++)
                grid(ws[w], hs[h], t);
            probe_ch('\n');
        }
}

int main(void)
{
    static const ULONG modes[] = { HIRES_KEY, LORES_KEY, HIRESLACE_KEY };
    static const char *names[] = { "hires", "lores", "hires laced" };
    static const UBYTE depths[] = { 1, 2, 3, 4, 5, 0 }, nums[] = { 3, 5, 6, 7, 9, 12, 0 };
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    for (i = 0; i < 256; i++)
        g_table[i] = 3;
    for (i = 0; i < 3; i++)
    {
        g_scr = OpenScreenTags(NULL, SA_DisplayID, modes[i], SA_Depth, 2, SA_Quiet, TRUE, TAG_END);
        g_win = g_scr ? OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_scr, WA_Width, 300, WA_Height, 130, TAG_END) : NULL;
        if (!g_win)
            return 20;
        P_SECTION(names[i]);
        probe_s("GTPA_Depth\n");
        sizes(GTPA_Depth, depths);
        if (!i)
        {
            probe_s("GTPA_NumColors\n");
            sizes(GTPA_NumColors, nums);
        }
        CloseWindow(g_win);
        CloseScreen(g_scr);
    }
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
