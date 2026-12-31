/*
 * Probe (Task S12b): GadTools gadgets pixel by pixel: disabled scrollers,
 * sliders and listviews, PGA_NewLook (not looked at) and PROPNEWLOOK, which a
 * program sets in the PropInfo itself (AmiBlitz's GTNewLookProp does), and MX
 * buttons; of scaled ones only where they are.  Found with AmiBlitz 3's
 * examples gtscroller, gtlistview and gtmx.
 * rdd: original look (prints gadgets and texts pixel by pixel)
 * rdd: the look is in ^  [-.o#*]+$ under ^(disabled|PROPNEWLOOK$|selected|20 x 12|not scaled|17 x 9)
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <exec/lists.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

static struct Screen *g_scr;
static struct Window *g_win;
static UWORD g_prop_flags;      /* set in the PropInfo of the gadgets */
static struct TextAttr g_topaz = { (STRPTR)"topaz.font", 8, 0, 0 };

static void show(const char *name, ULONG kind, WORD w, WORD h, WORD pw, WORD ph, struct TagItem *tags, BOOL later)
{
    struct NewGadget ng = { 20, 30, w, h, NULL, NULL, 1, PLACETEXT_RIGHT, NULL, NULL };
    struct Gadget *list = NULL, *g, *q;
    WORD x, y;

    ng.ng_VisualInfo = GetVisualInfoA(g_scr, NULL);
    ng.ng_TextAttr = &g_topaz;
    g = CreateContext(&list);
    g = CreateGadgetA(kind, g, &ng, tags);
    probe_s(name); probe_ch('\n');
    if (!g)
    {
        probe_s("  no gadget\n");
        return;
    }
    for (q = list->NextGadget; q; q = q->NextGadget)
    {
        if ((q->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
            ((struct PropInfo *)q->SpecialInfo)->Flags |= g_prop_flags;
        probe_s("  gadget "); probe_dec(q->LeftEdge); probe_ch(','); probe_dec(q->TopEdge);
        probe_ch(' '); probe_dec(q->Width); probe_ch('x'); probe_dec(q->Height);
        probe_s(q->Flags & GFLG_DISABLED ? " disabled" : ""); probe_ch('\n');
    }
    SetRast(g_win->RPort, 0);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);
    if (later)
    {
        GT_SetGadgetAttrs(g, g_win, NULL, GA_Disabled, TRUE, TAG_END);
        probe_s("  disabled later:");
        for (q = list->NextGadget; q; q = q->NextGadget)
            probe_s(q->Flags & GFLG_DISABLED ? " yes" : " no");
        probe_ch('\n');
    }
    for (y = 28; y < 30 + ph; y++)
    {
        probe_s("  ");
        for (x = 18; x < 20 + pw; x++)
            probe_ch(".#o*"[ReadPixel(g_win->RPort, x, y) & 3]);
        probe_ch('\n');
    }
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
    FreeVisualInfo(ng.ng_VisualInfo);
}

int main(void)
{
    static struct Node nodes[4];
    static const char *names[4] = { "Ab", "cd", "Ef", "gh" };
    static STRPTR labels[] = { (STRPTR)"a", (STRPTR)"b", NULL };
    static struct List items;
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    NewList(&items);
    for (i = 0; i < 4; i++)
    {
        nodes[i].ln_Name = (char *)names[i];
        AddTail(&items, &nodes[i]);
    }
    g_scr = LockPubScreen(NULL);
    g_win = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 120, WA_PubScreen, (ULONG)g_scr,
                           WA_SmartRefresh, TRUE, TAG_END);
    if (!g_win)
        return 20;
    {
        struct TagItem a[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem b[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { GTSC_Arrows, 12 }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem c[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { GTSC_Arrows, 10 }, { TAG_END, 0 } };
        struct TagItem d[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { GTSC_Arrows, 9 }, { PGA_Freedom, LORIENT_VERT }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem e[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { PGA_NewLook, TRUE }, { TAG_END, 0 } };
        struct TagItem f[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { PGA_NewLook, TRUE }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem v[] = { { GTSC_Total, 10 }, { GTSC_Visible, 3 }, { PGA_NewLook, TRUE }, { PGA_Freedom, LORIENT_VERT }, { TAG_END, 0 } };

        P_SECTION("SCROLLER_KIND");
        show("disabled", SCROLLER_KIND, 50, 12, 52, 14, a, FALSE);
        show("arrows, disabled", SCROLLER_KIND, 60, 11, 62, 13, b, FALSE);
        show("arrows, disabled later", SCROLLER_KIND, 60, 11, 62, 13, c, TRUE);
        show("vertical, disabled", SCROLLER_KIND, 16, 45, 18, 47, d, FALSE);
        show("new look", SCROLLER_KIND, 50, 12, 52, 14, e, FALSE);
        g_prop_flags = PROPNEWLOOK;
        show("PROPNEWLOOK", SCROLLER_KIND, 50, 12, 52, 14, e, FALSE);
        show("PROPNEWLOOK, disabled", SCROLLER_KIND, 50, 12, 52, 14, f, FALSE);
        show("PROPNEWLOOK, vertical", SCROLLER_KIND, 16, 35, 18, 37, v, FALSE);
        g_prop_flags = 0;
    }
    {
        struct TagItem a[] = { { GTSL_Max, 5 }, { GTSL_Level, 2 }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem b[] = { { GTSL_Max, 5 }, { GTSL_Level, 2 }, { PGA_NewLook, TRUE }, { TAG_END, 0 } };

        P_SECTION("SLIDER_KIND");
        show("disabled", SLIDER_KIND, 50, 12, 52, 14, a, FALSE);
        g_prop_flags = PROPNEWLOOK;
        show("PROPNEWLOOK", SLIDER_KIND, 50, 12, 52, 14, b, FALSE);
        g_prop_flags = 0;
    }
    {
        struct TagItem a[] = { { GTLV_Labels, (ULONG)&items }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem b[] = { { GTLV_Labels, (ULONG)&items }, { TAG_END, 0 } };
        struct TagItem c[] = { { GTLV_Labels, (ULONG)&items }, { PGA_NewLook, TRUE }, { TAG_END, 0 } };
        struct TagItem d[] = { { GTLV_Labels, (ULONG)&items }, { GTLV_ShowSelected, 0 }, { GTLV_Selected, 1 }, { GA_Disabled, TRUE }, { TAG_END, 0 } };

        P_SECTION("LISTVIEW_KIND");
        show("disabled", LISTVIEW_KIND, 50, 32, 52, 34, a, FALSE);
        show("disabled later", LISTVIEW_KIND, 50, 32, 52, 34, b, TRUE);
        g_prop_flags = PROPNEWLOOK;
        show("PROPNEWLOOK", LISTVIEW_KIND, 50, 32, 52, 34, c, FALSE);
        g_prop_flags = 0;
        show("selected, disabled", LISTVIEW_KIND, 50, 32, 52, 34, d, FALSE);
    }
    {
        static const WORD sizes[][2] = { { 17, 9 }, { 20, 9 }, { 17, 12 }, { 30, 15 }, { 13, 8 }, { 26, 9 } };
        struct TagItem a[] = { { GTMX_Labels, (ULONG)labels }, { TAG_IGNORE, 0 }, { TAG_END, 0 } };
        struct TagItem b[] = { { GTMX_Labels, (ULONG)labels }, { GTMX_Scaled, TRUE }, { TAG_IGNORE, 0 }, { TAG_END, 0 } };

        P_SECTION("MX_KIND");
        show("20 x 12, not scaled", MX_KIND, 20, 12, 36, 28, a, FALSE);
        a[1].ti_Tag = GA_Disabled; a[1].ti_Data = TRUE;
        show("not scaled, disabled", MX_KIND, 20, 12, 36, 28, a, FALSE);
        for (i = 0; i < 6; i++)
        {
            probe_dec(sizes[i][0]); probe_s(" x "); probe_dec(sizes[i][1]);
            show(" scaled", MX_KIND, sizes[i][0], sizes[i][1], sizes[i][0] + 16, i ? -30 : 24, b, FALSE);
        }
    }
    CloseWindow(g_win);
    UnlockPubScreen(NULL, g_scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
