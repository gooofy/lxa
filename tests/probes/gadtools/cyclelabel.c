/*
 * Probe (Phase 294): where the parts of a CYCLE_KIND gadget are, for several
 * sizes, label lengths and two fonts: the two lines right of its arrow image and
 * the label, also one that is wider than its room.  Where
 * the label is follows from a copy of it that Text() draws at a known place,
 * so nothing here depends on what the glyphs look like.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <string.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

#define LEFT 60
#define TOP 30
#define COPY_Y 100

static struct Window *g_win;
static APTR g_vi;

static struct RastPort g_temp;
static UBYTE g_line[512];

/* the first and last column and row with a pen in an area, relative to its corner */
struct Extent { WORD x0, y0, x1, y1; };

static struct Extent extent(WORD left, WORD top, WORD w, WORD h, UBYTE pen)
{
    struct Extent e = { 999, 999, -1, -1 };
    WORD x, y;

    for (y = 0; y < h; y++)
    {
        ReadPixelLine8(g_win->RPort, left, top + y, w, g_line, &g_temp);
        for (x = 0; x < w; x++)
            if (g_line[x] == pen)
            {
                if (x < e.x0) e.x0 = x;
                if (x > e.x1) e.x1 = x;
                if (y < e.y0) e.y0 = y;
                if (y > e.y1) e.y1 = y;
            }
    }
    return e;
}

static void put_range(const char *name, WORD a, WORD b)
{
    probe_s(name); probe_dec(a); probe_ch('-'); probe_dec(b);
}

static void show(UWORD size, WORD w, WORD h, const char *label)
{
    struct TextAttr ta = { (STRPTR)"topaz.font", size, 0, 0 };
    struct NewGadget ng = { LEFT, TOP, w, h, NULL, &ta, 1, 0, g_vi, NULL };
    STRPTR labels[2] = { (STRPTR)label, NULL };
    struct TagItem tags[] = { { GTCY_Labels, (ULONG)labels }, { TAG_END, 0 } };
    struct RastPort *rp = g_win->RPort;
    struct TextFont *font = OpenFont(&ta), *old = rp->Font;
    struct Gadget *list = NULL, *g = CreateGadgetA(CYCLE_KIND, CreateContext(&list), &ng, tags);
    struct Extent e, copy;
    WORD x;

    probe_s("topaz "); probe_dec(size); probe_ch(' '); probe_dec(w); probe_ch('x'); probe_dec(h);
    probe_s(", "); probe_dec(strlen(label)); probe_s(" letters:");
    if (!g || !font)
    {
        probe_s(" no gadget\n");
        return;
    }
    SetRast(rp, 0);
    SetFont(rp, font);
    SetAPen(rp, 1);
    SetDrMd(rp, JAM1);
    Move(rp, LEFT, COPY_Y + font->tf_Baseline);
    Text(rp, (STRPTR)label, strlen(label));
    copy = extent(LEFT, COPY_Y, 400, font->tf_YSize, 1);
    SetFont(rp, old);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);

    e = extent(LEFT + 2, TOP + 1, 17, h - 2, 1);
    probe_s(e.x1 >= 0 ? " arrow," : " no arrow,");
    e = extent(LEFT + 20, TOP + 1, 1, h - 2, 1);
    put_range(" dark line at 20, rows ", e.y0 + 1, e.y1 + 1);
    e = extent(LEFT + 21, TOP + 1, 1, h - 2, 2);
    put_range(", light one at 21, rows ", e.y0 + 1, e.y1 + 1);
    /* a label wider than the gadget is known by its end, any other one by its beginning; no size here
     * has one that ends in the frame, or begins in the lines */
    e = extent(LEFT + w, TOP + 1, 120, h - 2, 1);
    x = e.x1 + w - copy.x1;
    if (e.x1 < 0)
    {
        e = extent(LEFT + 22, TOP + 1, w - 24, h - 2, 1);
        x = e.x0 + 22 - copy.x0;
    }
    probe_s(", label at "); probe_dec(x);
    probe_ch(','); probe_dec(e.y0 + 1 - copy.y0);
    probe_ch('\n');
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
    CloseFont(font);
}

int main(void)
{
    static const char *labels[] = { "H", "HH", "HHH", "HHHHHHHH", NULL };
    static const WORD widths[] = { 60, 61, 104, 119, 0 };
    static const WORD heights[] = { 11, 12, 13, 15, 20, 0 };
    struct Screen *scr;
    WORD i, k, size;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    scr = LockPubScreen(NULL);
    g_win = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 480, WA_Height, 130, WA_PubScreen, (ULONG)scr,
                           WA_SmartRefresh, TRUE, TAG_END);
    g_vi = GetVisualInfoA(scr, NULL);
    if (!g_win || !g_vi)
        return 20;
    InitRastPort(&g_temp);
    g_temp.BitMap = AllocBitMap(512, 1, 8, 0, NULL);
    if (!g_temp.BitMap)
        return 20;
    for (size = 8; size <= 9; size++)
    {
        P_SECTION(size == 8 ? "topaz 8" : "topaz 9");
        for (k = 0; widths[k]; k++)
            for (i = 0; labels[i]; i++)
                show(size, widths[k], 14, labels[i]);
        for (k = 0; heights[k]; k++)
            show(size, 100, heights[k], labels[1]);
    }
    FreeBitMap(g_temp.BitMap);
    FreeVisualInfo(g_vi);
    CloseWindow(g_win);
    UnlockPubScreen(NULL, scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
