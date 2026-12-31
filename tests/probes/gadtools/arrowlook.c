/*
 * Probe (Task S12b): the arrows of GadTools scrollers in many sizes, pixel by
 * pixel, both ways, and a hash of them.  Found with AmiBlitz 3's example
 * gtscroller.  GadTools draws them itself, by a formula of the size, whatever the
 * look: plain lines, no artwork, so the output is compared for everybody.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

static struct Screen *g_scr;
static struct Window *g_win;

/* the arrows are the two boxes at the end of a scroller of w * h */
static void show(WORD w, WORD h, WORD arrows, BOOL vert)
{
    struct NewGadget ng = { 20, 30, w, h, NULL, NULL, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;
    WORD aw = vert ? w : arrows, ah = vert ? arrows : h, x, y, k;
    ULONG hash = 5381;

    ng.ng_VisualInfo = GetVisualInfoA(g_scr, NULL);
    g = CreateContext(&list);
    g = CreateGadget(SCROLLER_KIND, g, &ng, GTSC_Total, 50, GTSC_Visible, 5, GTSC_Arrows, arrows,
                     PGA_Freedom, vert ? LORIENT_VERT : LORIENT_HORIZ, TAG_END);
    probe_s(vert ? "up, down " : "left, right "); probe_dec(aw); probe_ch('x'); probe_dec(ah);
    if (!g)
    {
        probe_s(": no gadget\n");
        return;
    }
    probe_ch('\n');
    SetRast(g_win->RPort, 0);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);
    for (y = 0; y < ah; y++)
    {
        probe_s("  ");
        for (k = 0; k < 2; k++)
        {
            WORD left = vert ? 20 : 20 + w - (2 - k) * arrows, top = vert ? 30 + h - (2 - k) * arrows : 30;

            for (x = 0; x < aw; x++)
            {
                WORD pen = ReadPixel(g_win->RPort, left + x, top + y) & 3;

                hash = hash * 33 + pen;
                probe_ch(".#o*"[pen]);
            }
            probe_ch(k ? '\n' : ' ');
        }
    }
    probe_s("  hash "); probe_hex(hash, 8); probe_ch('\n');
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
    FreeVisualInfo(ng.ng_VisualInfo);
}

int main(void)
{
    static const WORD across[][2] = {   /* arrows, height */
        { 16, 11 }, { 16, 12 }, { 16, 13 }, { 16, 14 }, { 16, 15 }, { 16, 20 }, { 12, 12 }, { 13, 11 },
        { 15, 13 }, { 18, 12 }, { 20, 16 }, { 25, 11 }, { 10, 10 }, { 8, 8 }, { 16, 7 }
    };
    static const WORD down[][2] = {     /* width, arrows */
        { 16, 8 }, { 16, 11 }, { 18, 10 }, { 20, 12 }, { 24, 16 }, { 15, 11 }, { 13, 9 }, { 10, 10 }, { 8, 12 }, { 16, 6 }
    };
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    g_scr = LockPubScreen(NULL);
    g_win = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 200, WA_PubScreen, (ULONG)g_scr,
                           WA_SmartRefresh, TRUE, TAG_END);
    if (!g_win)
        return 20;
    for (i = 0; i < (WORD)(sizeof(across) / sizeof(across[0])); i++)
        show(120, across[i][1], across[i][0], FALSE);
    for (i = 0; i < (WORD)(sizeof(down) / sizeof(down[0])); i++)
        show(down[i][0], 120, down[i][1], TRUE);
    CloseWindow(g_win);
    UnlockPubScreen(NULL, g_scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
