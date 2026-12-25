/*
 * Probe (Phase 281): GT_GetGadgetAttrs(): each documented attribute asked of
 * each kind of gadget.
 */
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GadToolsBase;

static STRPTR labels[] = { (STRPTR)"one", (STRPTR)"two", (STRPTR)"three", NULL };
static struct List lines;
static struct Node nodes[12];

#define A(t, ptr) { #t, t, ptr }
static const struct { const char *name; Tag tag; BOOL ptr; } attrs[] = {
    A(GA_Disabled, FALSE), A(GTCB_Checked, FALSE), A(GTCY_Active, FALSE), A(GTCY_Labels, TRUE),
    A(GTIN_Number, FALSE), A(GTLV_Top, FALSE), A(GTLV_Labels, TRUE), A(GTLV_Selected, FALSE),
    A(GTMX_Active, FALSE), A(GTNM_Number, FALSE), A(GTPA_Color, FALSE), A(GTPA_ColorOffset, FALSE),
    A(GTSC_Top, FALSE), A(GTSC_Total, FALSE), A(GTSC_Visible, FALSE),
    A(GTSL_Min, FALSE), A(GTSL_Max, FALSE), A(GTSL_Level, FALSE), A(GTST_String, TRUE), A(GTTX_Text, TRUE)
};

static void ask(struct Gadget *g, struct Window *w)
{
    WORD i;

    for (i = 0; i < (WORD)(sizeof(attrs) / sizeof(attrs[0])); i++) {
        ULONG v = 0x12345678;
        LONG n = GT_GetGadgetAttrs(g, w, NULL, attrs[i].tag, (ULONG)&v, TAG_END);

        if (!n && v == 0x12345678)
            continue;
        probe_ch(' ');
        probe_s(attrs[i].name);
        if (n != 1)
            ps_kv(" n", n);
        if (!attrs[i].ptr)
            ps_kv("", v);
        else
            probe_s(v == (ULONG)labels ? "=labels" : v == (ULONG)&lines ? "=lines" :
                    !v ? "=NULL" : "=");
        if (attrs[i].tag == GTST_String || attrs[i].tag == GTTX_Text)
            probe_s(v ? (char *)v : "");
    }
    probe_ch('\n');
}

int main(void)
{
    static const struct { const char *name; ULONG kind; struct TagItem at[5], set[4]; } k[] = {
        { "BUTTON", BUTTON_KIND, { { TAG_END } }, { { TAG_END } } },
        { "CHECKBOX", CHECKBOX_KIND, { { GTCB_Checked, TRUE }, { TAG_END } }, { { GTCB_Checked, FALSE }, { TAG_END } } },
        { "CYCLE", CYCLE_KIND, { { GTCY_Labels, (ULONG)labels }, { GTCY_Active, 1 }, { TAG_END } },
          { { GTCY_Active, 2 }, { TAG_END } } },
        { "INTEGER", INTEGER_KIND, { { GTIN_Number, 42 }, { TAG_END } }, { { GTIN_Number, 43 }, { TAG_END } } },
        { "LISTVIEW", LISTVIEW_KIND, { { GTLV_Labels, (ULONG)&lines }, { GTLV_Top, 2 }, { TAG_END } },
          { { GTLV_Top, 3 }, { GTLV_Selected, 4 }, { TAG_END } } },
        { "LISTVIEW, GTLV_ShowSelected", LISTVIEW_KIND,
          { { GTLV_Labels, (ULONG)&lines }, { GTLV_ShowSelected, 0 }, { GTLV_Selected, 4 }, { TAG_END } },
          { { GTLV_Selected, 77 }, { TAG_END } } },
        { "MX", MX_KIND, { { GTMX_Labels, (ULONG)labels }, { GTMX_Active, 1 }, { TAG_END } },
          { { GTMX_Active, 2 }, { TAG_END } } },
        { "NUMBER", NUMBER_KIND, { { GTNM_Number, -5 }, { TAG_END } }, { { GTNM_Number, 6 }, { TAG_END } } },
        { "PALETTE", PALETTE_KIND, { { GTPA_Depth, 2 }, { GTPA_Color, 1 }, { TAG_END } },
          { { GTPA_Color, 2 }, { TAG_END } } },
        { "SCROLLER", SCROLLER_KIND, { { GTSC_Top, 3 }, { GTSC_Total, 20 }, { GTSC_Visible, 5 }, { TAG_END } },
          { { GTSC_Top, 18 }, { TAG_END } } },
        { "SCROLLER, defaults", SCROLLER_KIND, { { TAG_END } }, { { GTSC_Total, 10 }, { TAG_END } } },
        { "SLIDER", SLIDER_KIND, { { GTSL_Min, 2 }, { GTSL_Max, 9 }, { GTSL_Level, 4 }, { TAG_END } },
          { { GTSL_Level, 8 }, { TAG_END } } },
        { "SLIDER, defaults", SLIDER_KIND, { { TAG_END } }, { { GTSL_Max, 5 }, { TAG_END } } },
        { "SLIDER, level beyond the new GTSL_Max", SLIDER_KIND, { { GTSL_Level, 9 }, { TAG_END } }, { { GTSL_Max, 5 }, { TAG_END } } },
        { "SLIDER, level below the new GTSL_Min", SLIDER_KIND, { { GTSL_Level, 2 }, { TAG_END } }, { { GTSL_Min, 5 }, { TAG_END } } },
        { "STRING", STRING_KIND, { { GTST_String, (ULONG)"text" }, { TAG_END } }, { { GTST_String, (ULONG)"new" }, { TAG_END } } },
        { "TEXT", TEXT_KIND, { { GTTX_Text, (ULONG)"text" }, { TAG_END } }, { { GTTX_Text, (ULONG)"new" }, { TAG_END } } }
    };
    static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
    struct Screen *scr;
    APTR vi;
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!GadToolsBase)
        return 20;
    NewList(&lines);
    for (i = 0; i < 12; i++) {
        nodes[i].ln_Name = (char *)"line";
        AddTail(&lines, &nodes[i]);
    }
    scr = LockPubScreen(NULL);
    vi = GetVisualInfo(scr, TAG_END);
    for (i = 0; i < (WORD)(sizeof(k) / sizeof(k[0])); i++) {
        struct Gadget *list = NULL, *g;
        struct NewGadget ng;
        struct Window *w;
        static const struct TagItem off[] = { { GA_Disabled, TRUE }, { TAG_END } };

        P_SECTION(k[i].name);
        memset(&ng, 0, sizeof(ng));
        ng.ng_VisualInfo = vi;
        ng.ng_TextAttr = &topaz;
        ng.ng_LeftEdge = 20;
        ng.ng_TopEdge = 20;
        ng.ng_Width = 150;
        ng.ng_Height = k[i].kind == LISTVIEW_KIND || k[i].kind == PALETTE_KIND ? 44 : 14;
        g = CreateGadgetA(k[i].kind, CreateContext(&list), &ng, (struct TagItem *)k[i].at);
        if (!g)
            return 20;
        w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 100, WA_Gadgets, (ULONG)list, TAG_END);
        if (!w)
            return 20;
        GT_RefreshWindow(w, NULL);
        probe_s("created:");
        ask(g, w);
        GT_SetGadgetAttrsA(g, w, NULL, (struct TagItem *)k[i].set);
        probe_s("changed:");
        ask(g, w);
        GT_SetGadgetAttrsA(g, w, NULL, (struct TagItem *)off);
        probe_s("disabled:");
        ask(g, w);
        CloseWindow(w);
        FreeGadgets(list);
    }
    P_SECTION("no gadget");
    ask(NULL, NULL);
    FreeVisualInfo(vi);
    UnlockPubScreen(NULL, scr);
    return 0;
}
