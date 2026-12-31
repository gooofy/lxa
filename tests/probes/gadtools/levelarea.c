/*
 * Probe (Task S12i): how much of the window the level of a slider covers, when
 * GT_RefreshWindow() draws it and when it changes: the box in which a background of
 * pen 2 is gone, and the pixels of each pen in it.  Asm-Pro has the frame of
 * another gadget where the longest level would end.  And where the level is: without
 * GTSL_MaxPixelLen that depends on the first one.
 * rdd: original look (prints numbers of text pixels)
 * rdd: the look is in pens [1-9]\d*( [1-9]\d*)?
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
static struct TextAttr g_topaz = { (STRPTR)"topaz.font", 8, 0, 0 };

static void area(const char *name)
{
    WORD x, y, x0 = 999, y0 = 999, x1 = -1, y1 = -1, n[4] = { 0, 0, 0, 0 };

    for (y = 20; y < 66; y++)
        for (x = 10; x < 230; x++)
        {
            UBYTE p = ReadPixel(g_win->RPort, x, y) & 3;

            if (p == 2 || (x >= 80 && x < 160 && y >= 36 && y < 48))    /* the slider */
                continue;
            n[p]++;
            x0 = x < x0 ? x : x0;
            x1 = x > x1 ? x : x1;
            y0 = y < y0 ? y : y0;
            y1 = y > y1 ? y : y1;
        }
    probe_s(name);
    if (x1 >= 0)
    {
        probe_s(": "); probe_dec(x0); probe_ch(','); probe_dec(y0);
        probe_ch('-'); probe_dec(x1); probe_ch(','); probe_dec(y1);
        probe_s(" pens "); probe_dec(n[0]); probe_ch(' '); probe_dec(n[1]);
    }
    probe_ch('\n');
    SetAPen(g_win->RPort, 2);
    RectFill(g_win->RPort, 10, 20, 229, 65);
}

static void slider(const char *name, ULONG place, ULONG just, ULONG pixels, LONG level)
{
    struct NewGadget ng = { 80, 36, 80, 12, NULL, NULL, 1, 0, NULL, NULL };
    static const WORD levels[] = { 7, 123, 45, 1, 1000 };
    struct Gadget *list = NULL, *g;
    APTR vi = GetVisualInfoA(g_scr, NULL);
    struct TagItem tags[] = { { GTSL_Min, 0 }, { GTSL_Max, 1000 }, { GTSL_Level, level },
                              { GTSL_LevelFormat, (ULONG)"%ld" }, { GTSL_MaxLevelLen, 5 },
                              { GTSL_LevelPlace, place }, { GTSL_Justification, just },
                              { pixels ? GTSL_MaxPixelLen : TAG_IGNORE, pixels }, { TAG_END } };
    WORD i;

    probe_s("-- ");
    probe_s(name);
    probe_ch('\n');
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = &g_topaz;
    g = CreateGadgetA(SLIDER_KIND, CreateContext(&list), &ng, tags);
    if (!g)
        return;
    AddGList(g_win, list, -1, -1, NULL);
    SetAPen(g_win->RPort, 2);
    RectFill(g_win->RPort, 10, 20, 229, 65);
    GT_RefreshWindow(g_win, NULL);
    area("GT_RefreshWindow()");
    GT_RefreshWindow(g_win, NULL);
    area("again");
    for (i = 0; i < 5; i++)
    {
        struct TagItem set[] = { { GTSL_Level, levels[i] }, { TAG_END } };

        GT_SetGadgetAttrsA(g, g_win, NULL, set);
        probe_dec(levels[i]);
        area("");
    }
    GT_RefreshWindow(g_win, NULL);
    area("GT_RefreshWindow()");
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
    FreeVisualInfo(vi);
}

int main(void)
{
    static struct TagItem win[] = { { WA_Left, 0 }, { WA_Top, 20 }, { WA_Width, 260 }, { WA_Height, 100 },
                                    { WA_Activate, FALSE }, { TAG_END } };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    g_scr = LockPubScreen(NULL);
    g_win = OpenWindowTagList(NULL, win);
    if (g_win)
    {
        slider("left", PLACETEXT_LEFT, GTJ_LEFT, 0, 45);
        slider("left, at first 7", PLACETEXT_LEFT, GTJ_LEFT, 0, 7);
        slider("left, at first 1000", PLACETEXT_LEFT, GTJ_LEFT, 0, 1000);
        slider("above, at first 7", PLACETEXT_ABOVE, GTJ_LEFT, 0, 7);
        slider("left, GTJ_RIGHT", PLACETEXT_LEFT, GTJ_RIGHT, 0, 45);
        slider("left, GTJ_CENTER", PLACETEXT_LEFT, GTJ_CENTER, 0, 45);
        slider("left, 60 pixels", PLACETEXT_LEFT, GTJ_LEFT, 60, 45);
        slider("left, GTJ_RIGHT, 60 pixels", PLACETEXT_LEFT, GTJ_RIGHT, 60, 45);
        slider("right", PLACETEXT_RIGHT, GTJ_LEFT, 0, 45);
        slider("above", PLACETEXT_ABOVE, GTJ_LEFT, 0, 45);
        slider("above, GTJ_RIGHT", PLACETEXT_ABOVE, GTJ_RIGHT, 0, 45);
        slider("above, 60 pixels", PLACETEXT_ABOVE, GTJ_LEFT, 60, 45);
        slider("below, GTJ_CENTER", PLACETEXT_BELOW, GTJ_CENTER, 0, 45);
        slider("right, GTJ_RIGHT", PLACETEXT_RIGHT, GTJ_RIGHT, 0, 45);
        slider("right, GTJ_CENTER", PLACETEXT_RIGHT, GTJ_CENTER, 0, 45);
        slider("right, 60 pixels", PLACETEXT_RIGHT, GTJ_LEFT, 60, 45);
        CloseWindow(g_win);
    }
    UnlockPubScreen(NULL, g_scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    probe_flush();
    return 0;
}
