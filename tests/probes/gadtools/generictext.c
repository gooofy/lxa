/*
 * Probe (Task S12i): a text of a program's own over GadTools gadgets.  reqtools.library
 * shows the lines of its message window as IntuiTexts of a GENERIC_KIND gadget
 * without a size, which lies over the frame of a TEXT_KIND gadget and is added with
 * it to an open window: what is drawn by RefreshGadgets(), and what is left after
 * GT_RefreshWindow().  Then who draws what of each kind: Intuition, or GadTools in
 * GT_RefreshWindow() and GT_BeginRefresh().
 *
 * Not shown, because lxa does it otherwise and nobody sees it: how much of the
 * background of a slider's level, a string gadget, and of knobs, colours and lines that
 * GT_SetGadgetAttrs() changes is drawn anew.
 * rdd: original look (prints rows of text pixels)
 * rdd: the look is in (?<= )[1-9]\d*(?=( \d+){0,3}$)
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

static struct Screen *g_scr;
static struct Window *g_win;
static struct RastPort g_temp;          /* for ReadPixelLine8(), one line */
static struct TextAttr g_topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
static struct IntuiText g_line2 = { 1, 0, JAM1, 6, 12, &g_topaz, (UBYTE *)"T", NULL };
static struct IntuiText g_line = { 1, 0, JAM1, 6, 3, &g_topaz, (UBYTE *)"E", &g_line2 };

/* the pixels of a box of the window that are not pen 0, and where */
static void box(const char *name, WORD l, WORD t, WORD w, WORD h)
{
    WORD x, y;
    LONG n[4] = { 0, 0, 0, 0 };
    static UBYTE line[176];

    for (y = t; y < t + h; y++)
    {
        ReadPixelLine8(g_win->RPort, l, y, w, line, &g_temp);
        for (x = 0; x < w; x++)
            n[line[x] & 3]++;
    }
    probe_s("  ");
    probe_s(name);
    for (x = 0; x < 4; x++)
    {
        probe_ch(' ');
        probe_dec(n[x]);
    }
    probe_ch('\n');
    probe_flush();
}

static void looks(const char *name)
{
    probe_s(name);
    probe_ch('\n');
    box("line 1", 26, 33, 8, 8);
    box("line 2", 26, 42, 8, 8);
    box("all", 18, 28, 66, 34);
}

static void run(const char *name, struct TagItem *tags, WORD size, BOOL first)
{
    struct NewGadget ng = { 20, 30, 60, 30, NULL, NULL, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g, *own;
    APTR vi = GetVisualInfoA(g_scr, NULL);

    probe_s("--- ");
    probe_s(name);
    probe_ch('\n');
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = &g_topaz;
    g = CreateContext(&list);
    if (!first)
        g = CreateGadgetA(TEXT_KIND, g, &ng, tags);
    ng.ng_Width = ng.ng_Height = size;
    own = g = CreateGadgetA(GENERIC_KIND, g, &ng, NULL);
    ng.ng_Width = 60;
    ng.ng_Height = 30;
    if (first)
        g = CreateGadgetA(TEXT_KIND, g, &ng, tags);
    if (!g)
    {
        probe_s("no gadget\n");
        return;
    }
    own->GadgetType |= GTYP_BOOLGADGET;
    own->Flags |= GFLG_GADGIMAGE | GFLG_GADGHNONE;
    own->GadgetText = &g_line;
    SetAPen(g_win->RPort, 0);
    RectFill(g_win->RPort, 10, 20, 100, 70);
    AddGList(g_win, list, -1, -1, NULL);
    looks("added");
    RefreshGadgets(list, g_win, NULL);
    looks("RefreshGadgets()");
    GT_RefreshWindow(g_win, NULL);
    looks("GT_RefreshWindow()");
    SetAPen(g_win->RPort, 2);
    RectFill(g_win->RPort, 22, 31, 77, 58);
    GT_RefreshWindow(g_win, NULL);
    looks("GT_RefreshWindow() over another colour");
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
    FreeVisualInfo(vi);
}

/* who draws what of a kind, in pixels of each pen: Intuition, and GadTools over
 * a window filled with pen 2 */
static void kind(const char *name, ULONG k, struct TagItem *tags, struct TagItem *change)
{
    struct NewGadget ng = { 50, 30, 60, 30, (UBYTE *)"L", NULL, 1, PLACETEXT_LEFT, NULL, NULL };
    struct Gadget *list = NULL, *g;
    APTR vi = GetVisualInfoA(g_scr, NULL);

    probe_s("--- ");
    probe_s(name);
    probe_ch('\n');
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = &g_topaz;
    if (k == MX_KIND)
        ng.ng_Width = 17;
    g = CreateGadgetA(k, CreateContext(&list), &ng, tags);
    if (!g)
    {
        probe_s("no gadget\n");
        return;
    }
    SetAPen(g_win->RPort, 0);
    RectFill(g_win->RPort, 10, 20, 150, 80);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    box("RefreshGList()", 10, 20, 141, 61);
    GT_RefreshWindow(g_win, NULL);
    box("GT_RefreshWindow()", 10, 20, 141, 61);
    if (k == SLIDER_KIND || k == STRING_KIND)
        goto end;
    SetAPen(g_win->RPort, 2);
    RectFill(g_win->RPort, 10, 20, 150, 80);
    RefreshGList(list, g_win, NULL, -1);
    box("RefreshGList() over pen 2", 10, 20, 141, 61);
    RectFill(g_win->RPort, 10, 20, 150, 80);
    GT_RefreshWindow(g_win, NULL);
    box("GT_RefreshWindow() over pen 2", 10, 20, 141, 61);
    RectFill(g_win->RPort, 10, 20, 150, 80);
    if (change)
    {
        GT_SetGadgetAttrsA(g, g_win, NULL, change);
        box("GT_SetGadgetAttrs() over pen 2", 10, 20, 141, 61);
    }
end:
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
    FreeVisualInfo(vi);
}

/* a window in front was there: who draws the text, the level and the lines again */
static void damaged(BOOL gt)
{
    static struct TagItem win[] = { { WA_Left, 0 }, { WA_Top, 20 }, { WA_Width, 200 }, { WA_Height, 100 },
                                    { WA_Activate, FALSE }, { WA_SimpleRefresh, TRUE },
                                    { WA_IDCMP, IDCMP_REFRESHWINDOW }, { TAG_END } };
    static struct TagItem cover[] = { { WA_Left, 5 }, { WA_Top, 35 }, { WA_Width, 190 }, { WA_Height, 80 },
                                      { WA_Activate, FALSE }, { TAG_END } };
    static struct TagItem text[] = { { GTTX_Border, TRUE }, { GTTX_Text, (ULONG)"mmm" }, { TAG_END } };
    static struct TagItem level[] = { { GTSL_Level, 5 }, { GTSL_LevelFormat, (ULONG)"%ld" }, { GTSL_MaxLevelLen, 2 },
                                      { TAG_END } };
    struct NewGadget ng = { 20, 30, 60, 20, NULL, NULL, 1, 0, NULL, NULL };
    struct Window *old = g_win, *w;
    struct Gadget *list = NULL, *g;
    struct IntuiMessage *m;
    APTR vi = GetVisualInfoA(g_scr, NULL);

    probe_s(gt ? "--- damage, GT_BeginRefresh()\n" : "--- damage, BeginRefresh()\n");
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = &g_topaz;
    g = CreateGadgetA(TEXT_KIND, CreateContext(&list), &ng, text);
    ng.ng_TopEdge = 60;
    ng.ng_LeftEdge = 40;
    g = CreateGadgetA(SLIDER_KIND, g, &ng, level);
    g_win = OpenWindowTagList(NULL, win);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);
    box("before", 10, 20, 141, 61);
    w = OpenWindowTagList(NULL, cover);
    CloseWindow(w);
    WaitPort(g_win->UserPort);
    box("uncovered", 10, 20, 141, 61);
    while ((m = GT_GetIMsg(g_win->UserPort)))
        GT_ReplyIMsg(m);
    if (gt)
        GT_BeginRefresh(g_win);
    else
        BeginRefresh(g_win);
    box("begun", 10, 20, 141, 61);
    if (gt)
        GT_EndRefresh(g_win, TRUE);
    else
        EndRefresh(g_win, TRUE);
    box("ended", 10, 20, 141, 61);
    GT_RefreshWindow(g_win, NULL);
    box("GT_RefreshWindow()", 10, 20, 141, 61);
    RemoveGList(g_win, list, -1);
    CloseWindow(g_win);
    FreeGadgets(list);
    FreeVisualInfo(vi);
    g_win = old;
}

int main(void)
{
    static struct List lv;
    static struct Node nodes[3];
    static struct TagItem li[] = { { GTLV_Labels, (ULONG)&lv }, { TAG_END } };
    static struct TagItem plain[] = { { GTTX_Text, (ULONG)"mmm" }, { TAG_END } };
    static struct TagItem number[] = { { GTNM_Number, 123 }, { TAG_END } };
    static struct TagItem bnumber[] = { { GTNM_Border, TRUE }, { GTNM_Number, 123 }, { TAG_END } };
    static struct TagItem ntext[] = { { GTTX_Text, (ULONG)"wi" }, { TAG_END } };
    static struct TagItem nnumber[] = { { GTNM_Number, 7 }, { TAG_END } };
    static struct TagItem on[] = { { GTCB_Checked, TRUE }, { TAG_END } };
    static struct TagItem off[] = { { GTCB_Checked, FALSE }, { TAG_END } };
    static STRPTR labels[] = { (STRPTR)"aa", (STRPTR)"bb", NULL };
    static struct TagItem cy[] = { { GTCY_Labels, (ULONG)labels }, { TAG_END } };
    static struct TagItem ncy[] = { { GTCY_Active, 1 }, { TAG_END } };
    static struct TagItem mx[] = { { GTMX_Labels, (ULONG)labels }, { TAG_END } };
    static STRPTR ulabels[] = { (STRPTR)"_aa", (STRPTR)"b_b", NULL };
    static struct TagItem umx[] = { { GTMX_Labels, (ULONG)ulabels }, { GT_Underscore, '_' }, { TAG_END } };
    static struct TagItem nmx[] = { { GTMX_Active, 1 }, { TAG_END } };
    static struct TagItem sl[] = { { GTSL_Level, 5 }, { GTSL_LevelFormat, (ULONG)"%ld" }, { GTSL_MaxLevelLen, 2 },
                                   { TAG_END } };
    static struct TagItem sc[] = { { GTSC_Top, 1 }, { GTSC_Total, 9 }, { GTSC_Visible, 3 }, { GTSC_Arrows, 10 },
                                   { TAG_END } };
    static struct TagItem st[] = { { GTST_String, (ULONG)"mmm" }, { TAG_END } };
    static struct TagItem pa[] = { { GTPA_Depth, 2 }, { TAG_END } };
    static struct TagItem border[] = { { GTTX_Border, TRUE }, { TAG_END } };
    static struct TagItem text[] = { { GTTX_Border, TRUE }, { GTTX_Text, (ULONG)"mmm" }, { TAG_END } };
    static struct TagItem win[] = { { WA_Left, 0 }, { WA_Top, 20 }, { WA_Width, 200 }, { WA_Height, 100 },
                                    { WA_Activate, FALSE }, { TAG_END } };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    g_scr = LockPubScreen(NULL);
    g_win = OpenWindowTagList(NULL, win);
    NewList(&lv);
    nodes[0].ln_Name = "one";
    nodes[1].ln_Name = "two";
    nodes[2].ln_Name = "mmm";
    AddTail(&lv, &nodes[0]);
    AddTail(&lv, &nodes[1]);
    AddTail(&lv, &nodes[2]);
    InitRastPort(&g_temp);
    g_temp.BitMap = AllocBitMap(176, 1, 2, 0, NULL);
    if (g_win && g_temp.BitMap)
    {
        run("frame, own text without a size", border, 0, FALSE);
        run("frame, own text 10x10", border, 10, FALSE);
        run("frame with a text, own text", text, 0, FALSE);
        run("own text, frame", border, 0, TRUE);
        run("no frame, own text", NULL, 0, FALSE);
        kind("TEXT_KIND", TEXT_KIND, plain, ntext);
        kind("TEXT_KIND, border", TEXT_KIND, text, ntext);
        kind("NUMBER_KIND", NUMBER_KIND, number, nnumber);
        kind("NUMBER_KIND, border", NUMBER_KIND, bnumber, nnumber);
        kind("BUTTON_KIND", BUTTON_KIND, NULL, NULL);
        kind("CHECKBOX_KIND", CHECKBOX_KIND, on, off);
        kind("CYCLE_KIND", CYCLE_KIND, cy, ncy);
        kind("MX_KIND", MX_KIND, mx, nmx);
        kind("MX_KIND, underscore", MX_KIND, umx, NULL);
        kind("SLIDER_KIND", SLIDER_KIND, sl, NULL);
        kind("SCROLLER_KIND", SCROLLER_KIND, sc, NULL);
        kind("STRING_KIND", STRING_KIND, st, NULL);
        kind("PALETTE_KIND", PALETTE_KIND, pa, NULL);
        kind("LISTVIEW_KIND", LISTVIEW_KIND, li, NULL);
        damaged(TRUE);
        damaged(FALSE);
        CloseWindow(g_win);
    }
    FreeBitMap(g_temp.BitMap);
    UnlockPubScreen(NULL, g_scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    probe_flush();
    return 0;
}
