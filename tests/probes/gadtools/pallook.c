/*
 * Probe (Task S12b): PALETTE_KIND pixel by pixel (the chosen colour, the
 * indicator, GTPA_NumColors, GTPA_ColorTable, more colours than the screen
 * has) and what GT_SetGadgetAttrs() changes; new GTCY_Labels of a cycle gadget
 * and GA_Immediate of a string gadget.  Found with AmiBlitz 3's examples
 * gtpalette, gtchangecycle, gtstring and gtinteger.
 * rdd: original look (prints gadgets and texts pixel by pixel)
 * rdd: the look is in ^  [.o#*]+$ under ^(three labels|changed before)
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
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
static struct Gadget *g_list, *g_gad;
static APTR g_vi;
static WORD g_w, g_h;

static void pixels(void)
{
    WORD x, y;

    for (y = 30; y < 30 + g_h; y++)
    {
        probe_s("  ");
        for (x = 20; x < 20 + g_w; x++)
            probe_ch(".#o*"[ReadPixel(g_win->RPort, x, y) & 3]);
        probe_ch('\n');
    }
}

static void attrs(ULONG a, ULONG b)
{
    ULONG va = 0xdead, vb = 0xdead, n;

    n = GT_GetGadgetAttrs(g_gad, g_win, NULL, a, (ULONG)&va, b, (ULONG)&vb, TAG_END);
    probe_s("  attributes: "); probe_dec(n); probe_ch(' '); probe_dec(va); probe_ch(' '); probe_dec(vb); probe_ch('\n');
}

static void make(const char *name, ULONG kind, WORD w, WORD h, struct TagItem *tags, BOOL draw)
{
    struct NewGadget ng = { 20, 30, w, h, NULL, NULL, 1, 0, NULL, NULL };

    ng.ng_VisualInfo = g_vi;
    ng.ng_TextAttr = &g_topaz;
    g_w = w; g_h = h;
    g_list = NULL;
    g_gad = CreateGadgetA(kind, CreateContext(&g_list), &ng, tags);
    probe_s(name);
    if (!g_gad)
    {
        probe_s(": no gadget\n");
        return;
    }
    probe_s(": "); probe_dec(g_gad->LeftEdge); probe_ch(','); probe_dec(g_gad->TopEdge); probe_ch(' ');
    probe_dec(g_gad->Width); probe_ch('x'); probe_dec(g_gad->Height);
    probe_s(" activation "); probe_hex(g_gad->Activation, 4); probe_ch('\n');
    if (draw)
    {
        SetRast(g_win->RPort, 0);
        AddGList(g_win, g_list, -1, -1, NULL);
        RefreshGList(g_list, g_win, NULL, -1);
        pixels();
    }
}

static void set(const char *name, ULONG tag, ULONG data)
{
    GT_SetGadgetAttrs(g_gad, g_win, NULL, tag, data, TAG_END);
    probe_s(" "); probe_s(name); probe_ch('\n');
    pixels();
}

static void refresh(void)
{
    RefreshGList(g_list, g_win, NULL, -1);
    probe_s(" RefreshGList()\n");
    pixels();
}

static void drop(void)
{
    if (g_gad)
        RemoveGList(g_win, g_list, -1);
    FreeGadgets(g_list);
}

int main(void)
{
    static UBYTE table[8] = { 3, 0, 1, 2, 2, 3, 1, 0 }, other[8] = { 2, 2, 1, 1, 3, 3, 0, 0 };
    static STRPTR one[] = { (STRPTR)"foo", (STRPTR)"bar", (STRPTR)"snafu", NULL };
    static STRPTR two[] = { (STRPTR)"this", (STRPTR)"longer label", NULL };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    g_scr = LockPubScreen(NULL);
    g_vi = GetVisualInfoA(g_scr, NULL);
    g_win = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 300, WA_Height, 120, WA_PubScreen, (ULONG)g_scr,
                           WA_SmartRefresh, TRUE, TAG_END);
    if (!g_win)
        return 20;
    P_SECTION("PALETTE_KIND");
    {
        struct TagItem t[] = { { GTPA_Depth, 2 }, { GTPA_Color, 3 }, { TAG_IGNORE, 0 }, { TAG_IGNORE, 0 }, { TAG_END, 0 } };

        make("depth 2, colour 3", PALETTE_KIND, 60, 12, t, TRUE);
        set("GTPA_Color 1", GTPA_Color, 1);
        refresh();
        set("GTPA_Color 1 again", GTPA_Color, 1);
        set("GTPA_Color 5", GTPA_Color, 5);
        attrs(GTPA_Color, GTPA_ColorOffset);
        set("GTPA_Color 2", GTPA_Color, 2);
        set("GTPA_Color 0", GTPA_Color, 0);
        set("GTPA_Color 7", GTPA_Color, 7);
        attrs(GTPA_Color, GTPA_ColorOffset);
        set("GTPA_ColorOffset 1", GTPA_ColorOffset, 1);
        attrs(GTPA_Color, GTPA_ColorOffset);
        set("GTPA_ColorTable", GTPA_ColorTable, (ULONG)table);
        set("GA_Disabled", GA_Disabled, TRUE);
        drop();
        make("small", PALETTE_KIND, 40, 8, t, TRUE);
        drop();
        make("large", PALETTE_KIND, 60, 30, t, TRUE);
        drop();
        t[1].ti_Data = 6;
        t[0].ti_Data = 4;
        make("depth 4, colour 6", PALETTE_KIND, 80, 20, t, TRUE);
        drop();
        t[0].ti_Data = 2;
        t[1].ti_Data = 2;
        t[2].ti_Tag = GTPA_IndicatorWidth;
        t[2].ti_Data = 14;
        make("indicator width 14", PALETTE_KIND, 80, 12, t, TRUE);
        set("GTPA_Color 1", GTPA_Color, 1);
        refresh();
        set("GTPA_ColorOffset 1", GTPA_ColorOffset, 1);
        set("GTPA_ColorOffset 4", GTPA_ColorOffset, 4);
        attrs(GTPA_Color, GTPA_ColorOffset);
        set("GTPA_Color 1", GTPA_Color, 1);
        attrs(GTPA_Color, GTPA_ColorOffset);
        drop();
        t[2].ti_Tag = GTPA_IndicatorHeight;
        t[2].ti_Data = 8;
        make("indicator height 8", PALETTE_KIND, 60, 22, t, TRUE);
        drop();
        t[2].ti_Tag = GTPA_NumColors;
        t[2].ti_Data = 6;
        t[3].ti_Tag = GTPA_ColorTable;
        t[3].ti_Data = (ULONG)table;
        make("6 colours, table", PALETTE_KIND, 60, 22, t, TRUE);
        attrs(GTPA_Color, GTPA_NumColors);
        {
            ULONG t2 = 0;

            GT_GetGadgetAttrs(g_gad, g_win, NULL, GTPA_ColorTable, (ULONG)&t2, TAG_END);
            probe_s(t2 == (ULONG)table ? "  the table\n" : "  another table\n");
        }
        set("another table", GTPA_ColorTable, (ULONG)other);
        set("GTPA_Color 1", GTPA_Color, 1);
        set("GTPA_Color 0, not in the table's part", GTPA_Color, 0);
        attrs(GTPA_Color, GTPA_ColorOffset);
        set("no table", GTPA_ColorTable, 0);
        drop();
    }
    P_SECTION("CYCLE_KIND");
    {
        struct TagItem t[] = { { GTCY_Labels, (ULONG)one }, { GTCY_Active, 2 }, { TAG_END, 0 } };

        make("three labels", CYCLE_KIND, 130, 12, t, TRUE);
        set("two labels", GTCY_Labels, (ULONG)two);
        attrs(GTCY_Active, GTCY_Active);
        set("GTCY_Active 1", GTCY_Active, 1);
        set("three labels", GTCY_Labels, (ULONG)one);
        attrs(GTCY_Active, GTCY_Active);
        drop();
        t[1].ti_Data = 1;
        make("changed before it is in the window", CYCLE_KIND, 130, 12, t, FALSE);
        GT_SetGadgetAttrs(g_gad, NULL, NULL, GTCY_Labels, (ULONG)two, TAG_END);
        SetRast(g_win->RPort, 0);
        AddGList(g_win, g_list, -1, -1, NULL);
        RefreshGList(g_list, g_win, NULL, -1);
        pixels();
        drop();
    }
    P_SECTION("GA_Immediate");
    {
        static const struct { const char *name; ULONG kind; } k[] = {
            { "BUTTON_KIND", BUTTON_KIND }, { "CHECKBOX_KIND", CHECKBOX_KIND }, { "INTEGER_KIND", INTEGER_KIND },
            { "CYCLE_KIND", CYCLE_KIND }, { "PALETTE_KIND", PALETTE_KIND }, { "SCROLLER_KIND", SCROLLER_KIND },
            { "SLIDER_KIND", SLIDER_KIND }, { "STRING_KIND", STRING_KIND }, { "TEXT_KIND", TEXT_KIND },
            { "GENERIC_KIND", GENERIC_KIND } };
        struct TagItem t[] = { { GA_Immediate, TRUE }, { GTCY_Labels, (ULONG)one }, { TAG_END, 0 } };
        WORD i;

        for (i = 0; i < 10; i++)
        {
            t[0].ti_Data = TRUE;
            make(k[i].name, k[i].kind, 60, 14, t, FALSE);
            FreeGadgets(g_list);
            t[0].ti_Data = FALSE;
            make("  not", k[i].kind, 60, 14, t, FALSE);
            FreeGadgets(g_list);
        }
    }
    CloseWindow(g_win);
    FreeVisualInfo(g_vi);
    UnlockPubScreen(NULL, g_scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
