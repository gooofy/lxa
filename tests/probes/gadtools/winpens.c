/*
 * Probe (Task V1): the pens of the knob and its container in GadTools' scroller, slider and
 * listview, in windows with pens of their own and on a screen whose DrawInfo has others.
 *
 * A line has the number of pixels of each pen from 1 to 7 where the knob moves.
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
static APTR g_vi;

static struct Gadget *prop(struct Gadget *g)
{
    while (g && (g->GadgetType & GTYP_GTYPEMASK) != GTYP_PROPGADGET)
        g = g->NextGadget;
    return g;
}

static void show(const char *name, struct Window *w, struct Gadget *list)
{
    struct Gadget *g = prop(list);
    UWORD n[8];
    WORD x, y, i;

    for (i = 0; i < 8; i++)
        n[i] = 0;
    if (g)
        for (y = 0; y < g->Height; y++)
            for (x = 0; x < g->Width; x++)
                n[ReadPixel(w->RPort, g->LeftEdge + x, g->TopEdge + y) & 7]++;
    probe_s("  ");
    probe_s(name);
    probe_ch(':');
    for (i = 1; i < 8; i++)
    {
        probe_ch(' ');
        probe_dec(n[i]);
    }
    probe_ch('\n');
}

static void gadget(const char *name, struct Window *w, ULONG kind, struct TagItem *tags, struct TagItem *change, UWORD look)
{
    struct NewGadget ng = { 20, 30, 40, 10, NULL, NULL, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;

    ng.ng_VisualInfo = g_vi;
    if (kind == LISTVIEW_KIND)
        ng.ng_Height = 40;
    g = CreateGadgetA(kind, CreateContext(&list), &ng, tags);
    if (prop(list))
        ((struct PropInfo *)prop(list)->SpecialInfo)->Flags |= look;
    SetRast(w->RPort, 3);
    AddGList(w, list, -1, -1, NULL);
    RefreshGList(list, w, NULL, -1);
    GT_RefreshWindow(w, NULL);
    show(name, w, list);
    if (g && change)
    {
        GT_SetGadgetAttrsA(g, w, NULL, change);
        show("moved", w, list);
    }
    RemoveGList(w, list, -1);
    FreeGadgets(list);
}

/* the dots over a whole gadget that is disabled; pens 4 to 7, as arrows are artwork */
static void dots(const char *name, struct Window *w, ULONG kind, struct TagItem *tags)
{
    struct NewGadget ng = { 20, 30, 60, 10, NULL, NULL, 1, 0, NULL, NULL };
    struct Gadget *list = NULL;
    UWORD n[8] = { 0 };
    WORD x, y;

    ng.ng_VisualInfo = g_vi;
    if (kind == LISTVIEW_KIND)
        ng.ng_Height = 40;
    CreateGadgetA(kind, CreateContext(&list), &ng, tags);
    SetRast(w->RPort, 3);
    AddGList(w, list, -1, -1, NULL);
    RefreshGList(list, w, NULL, -1);
    GT_RefreshWindow(w, NULL);
    for (y = 28; y < 72; y++)
        for (x = 18; x < 82; x++)
            n[ReadPixel(w->RPort, x, y) & 7]++;
    probe_s("  ");
    probe_s(name);
    probe_ch(':');
    for (x = 4; x < 8; x++)
    {
        probe_ch(' ');
        probe_dec(n[x]);
    }
    probe_ch('\n');
    RemoveGList(w, list, -1);
    FreeGadgets(list);
}

static void window(const char *name, LONG detail, LONG block)
{
    static struct Node node[6];
    static struct List labels;
    struct TagItem scroller[] = { { GTSC_Total, 10 }, { GTSC_Visible, 5 }, { TAG_END, 0 } };
    struct TagItem scrolled[] = { { GTSC_Top, 5 }, { TAG_END, 0 } };
    struct TagItem slider[] = { { GTSL_Max, 15 }, { GTSL_Level, 3 }, { TAG_END, 0 } };
    struct TagItem slid[] = { { GTSL_Level, 9 }, { TAG_END, 0 } };
    struct TagItem list[] = { { GTLV_Labels, (ULONG)&labels }, { TAG_END, 0 } };
    struct TagItem gray[] = { { GTSC_Total, 10 }, { GTSC_Visible, 5 }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
    struct Window *w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 120, WA_CustomScreen,
                                      (ULONG)g_scr, WA_Borderless, TRUE, detail < 0 ? TAG_IGNORE : WA_DetailPen, detail,
                                      block < 0 ? TAG_IGNORE : WA_BlockPen, block, TAG_END);
    WORD i;

    if (!w)
        return;
    NewList(&labels);
    for (i = 0; i < 6; i++)
    {
        node[i].ln_Name = (char *)"";
        AddTail(&labels, &node[i]);
    }
    probe_s(name);
    probe_ch('\n');
    gadget("scroller", w, SCROLLER_KIND, scroller, scrolled, 0);
    gadget("slider", w, SLIDER_KIND, slider, slid, 0);
    gadget("listview", w, LISTVIEW_KIND, list, NULL, 0);
    gadget("scroller, disabled", w, SCROLLER_KIND, gray, NULL, 0);
    gadget("scroller, PROPNEWLOOK", w, SCROLLER_KIND, scroller, NULL, PROPNEWLOOK);
    gadget("scroller, PROPNEWLOOK, disabled", w, SCROLLER_KIND, gray, NULL, PROPNEWLOOK);
    if (block == 6)
    {
        struct TagItem a[] = { { GTSC_Total, 1 }, { GTSC_Visible, 1 }, { GTSC_Arrows, 16 }, { GA_Disabled, TRUE }, { TAG_END, 0 } };
        struct TagItem b[] = { { GTLV_Labels, (ULONG)&labels }, { GA_Disabled, TRUE }, { TAG_END, 0 } };

        dots("arrows, disabled", w, SCROLLER_KIND, a);
        dots("listview, disabled", w, LISTVIEW_KIND, b);
    }
    CloseWindow(w);
}

static void screen(const char *name, ULONG detail, ULONG block, UWORD *pens)
{
    g_scr = OpenScreenTags(NULL, SA_DisplayID, 0x29000, SA_Depth, 3, SA_Width, 640, SA_Height, 200, SA_Pens, (ULONG)pens,
                           SA_DetailPen, detail, SA_BlockPen, block, TAG_END);
    if (!g_scr)
        return;
    probe_s(name);
    probe_ch('\n');
    g_vi = GetVisualInfoA(g_scr, NULL);
    window("window without pens", -1, -1);
    window("window 5, 6", 5, 6);
    FreeVisualInfo(g_vi);
    CloseScreen(g_scr);
}

int main(void)
{
    static UWORD dri[] = { 4, 5, 1, 2, 3, 6, 7, 1, 2, (UWORD)~0 };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    screen("screen 0, 1", 0, 1, dri);
    screen("screen 2, 7", 2, 7, dri);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
