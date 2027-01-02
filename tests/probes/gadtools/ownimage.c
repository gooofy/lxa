/*
 * Probe (Task V1): what a program changes in a GadTools gadget after
 * CreateGadget().  GadToolsBox 3 makes its tool bar of BUTTON_KIND gadgets and
 * puts images of its own into GadgetRender and SelectRender.  And the pens of a
 * button's label for every place, with and without NG_HIGHLABEL (the editor AIDE of
 * ACE BASIC), on a screen where each pen of the DrawInfo has another number.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <graphics/text.h>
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
static APTR g_vi;
static struct TextAttr g_topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
/* a font of the probe's own, for the text whose pixels are shown: each character is a
 * block of 6x5 in the corner of 8x8 */
static struct TextAttr g_battr = { (STRPTR)"v1mark.font", 8, 0, FPF_ROMFONT };
static struct TextFont g_block;
static UBYTE g_bits[8] = { 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0, 0, 0 };
static ULONG g_loc[97];
/* boxes of pen 1 and 7, a line around 12x6 in pen 7, and a character in pen 7 */
static struct Image g_img = { 3, 2, 6, 3, 3, NULL, 0, 1, NULL };
static struct Image g_sel = { 5, 1, 6, 4, 3, NULL, 0, 7, NULL };
static WORD g_xy[] = { 0, 0, 11, 0, 11, 5, 0, 5, 0, 0 };
static struct Border g_border = { 1, 1, 7, 0, JAM1, 5, g_xy, NULL };
static struct IntuiText g_text = { 7, 0, JAM1, 8, 1, &g_battr, (UBYTE *)"M", NULL };

enum { RENDER = 1, SELECT = 2, NOTHING = 4, LINES = 8, WORDS = 16, WIDER = 32, HELD = 64, GRAY = 128,
       INVERTED = 256, BOXED = 512 };

static void pixels(WORD w, WORD h)
{
    WORD x, y;

    for (y = 28; y < 30 + h + 2; y++)
    {
        probe_s("  ");
        for (x = 18; x < 20 + w + 2; x++)
            probe_ch(".1234567"[ReadPixel(g_win->RPort, x, y) & 7]);
        probe_ch('\n');
    }
}

static void change(const char *name, ULONG kind, WORD w, WORD h, UWORD what, struct TagItem *tags)
{
    struct NewGadget ng = { 20, 30, 0, 0, NULL, &g_topaz, 1, PLACETEXT_RIGHT, NULL, NULL };
    struct Gadget *list = NULL, *g;
    APTR render, select, text;
    UWORD flags;

    ng.ng_VisualInfo = g_vi;
    ng.ng_Width = w;
    ng.ng_Height = h;
    g = CreateGadgetA(kind, CreateContext(&list), &ng, tags);
    probe_s(name);
    if (!g)
    {
        probe_s(": no gadget\n");
        return;
    }
    probe_ch('\n');
    if (kind == MX_KIND)
        g = list->NextGadget;
    render = g->GadgetRender;
    select = g->SelectRender;
    text = g->GadgetText;
    flags = g->Flags;
    if (what & RENDER)
        g->GadgetRender = &g_img;
    if (what & SELECT)
        g->SelectRender = &g_sel;
    if (what & (NOTHING | LINES))
    {
        g->GadgetRender = what & LINES ? &g_border : NULL;
        g->Flags &= ~GFLG_GADGIMAGE;
    }
    if (what & WORDS)
        g->GadgetText = &g_text;
    if (what & WIDER)
        g->Width += 6;
    if (what & HELD)
        g->Flags |= GFLG_SELECTED;
    if (what & GRAY)
        g->Flags |= GFLG_DISABLED;
    if (what & (INVERTED | BOXED))
        g->Flags = (g->Flags & ~GFLG_GADGHIGHBITS) | (what & BOXED ? GFLG_GADGHBOX : GFLG_GADGHCOMP);
    SetRast(g_win->RPort, 0);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);
    pixels(w + (what & WIDER ? 6 : 0), h);
    RemoveGList(g_win, list, -1);
    g->GadgetRender = render;
    g->SelectRender = select;
    g->GadgetText = text;
    g->Flags = flags;
    FreeGadgets(list);
}

/* which pens are in the box */
static void pens(const char *name, WORD l, WORD t, WORD w, WORD h)
{
    WORD x, y, i;
    UBYTE seen = 0;

    for (y = t; y < t + h; y++)
        for (x = l; x < l + w; x++)
            seen |= 1 << (ReadPixel(g_win->RPort, x, y) & 7);
    probe_s(name);
    for (i = 1; i < 8; i++)
        if (seen & (1 << i))
            probe_ch('0' + i);
    if (!(seen & 0xfe))
        probe_ch('-');
}

static void label(const char *name, ULONG kind, ULONG place, UBYTE us)
{
    static const UWORD states[] = { 0, GFLG_SELECTED, GFLG_DISABLED, GFLG_DISABLED | GFLG_SELECTED };
    static const char *names[] = { "  normal:", "  selected:", "  disabled:", "  both:" };
    static STRPTR empty[] = { (STRPTR)"", NULL };
    struct TagItem tags[] = { { GT_Underscore, us }, { GTCY_Labels, (ULONG)empty }, { TAG_END, 0 } };
    struct NewGadget ng = { 60, 30, 40, 14, (UBYTE *)"M_M", &g_topaz, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;
    WORD i;

    if (!us)
    {
        tags[0].ti_Tag = TAG_IGNORE;
        ng.ng_GadgetText = (UBYTE *)"MM";
    }
    ng.ng_VisualInfo = g_vi;
    ng.ng_Flags = place;
    g = CreateGadgetA(kind, CreateContext(&list), &ng, tags);
    probe_s(name);
    if (!g)
    {
        probe_s(": no gadget\n");
        return;
    }
    probe_s(g->GadgetText ? ": text in pen " : ": no text");
    if (g->GadgetText)
        probe_dec(((struct IntuiText *)g->GadgetText)->FrontPen);
    probe_ch('\n');
    AddGList(g_win, list, -1, -1, NULL);
    for (i = 0; i < 4; i++)
    {
        g->Flags = (g->Flags & ~(GFLG_SELECTED | GFLG_DISABLED)) | states[i];
        SetRast(g_win->RPort, 0);
        RefreshGList(list, g_win, NULL, -1);
        GT_RefreshWindow(g_win, NULL);
        probe_s(names[i]);
        pens(" inside ", 62, 31, 36, 12);
        pens(", beside ", 8, 30, 52, 14);
        pens(" ", 100, 30, 52, 14);
        pens(", above and below ", 60, 16, 40, 14);
        pens(" ", 60, 44, 40, 14);
        probe_ch('\n');
    }
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
}

int main(void)
{
    static UWORD dri[] = { 0, 1, 2, 3, 4, 5, 6, 0, 7, (UWORD)~0 };
    static STRPTR names[] = { (STRPTR)"", (STRPTR)"", NULL };
    struct TagItem cy[] = { { GTCY_Labels, (ULONG)names }, { TAG_END, 0 } };
    struct TagItem mx[] = { { GTMX_Labels, (ULONG)names }, { GTMX_Active, 1 }, { TAG_END, 0 } };
    static const struct { const char *name; UWORD what; } cases[] = {
        { "as it was made", 0 },
        { "GadgetRender", RENDER },
        { "GadgetRender, selected", RENDER | HELD },
        { "SelectRender", SELECT },
        { "SelectRender, selected", SELECT | HELD },
        { "both", RENDER | SELECT },
        { "both, selected", RENDER | SELECT | HELD },
        { "both, disabled", RENDER | SELECT | GRAY },
        { "GadgetRender, selected, GADGHCOMP", RENDER | HELD | INVERTED },
        { "GadgetRender, selected, GADGHBOX", RENDER | HELD | BOXED },
        { "selected, GADGHCOMP", HELD | INVERTED },
        { "no GadgetRender", NOTHING },
        { "a border", LINES },
        { "GadgetText", WORDS },
        { "GadgetText, selected", WORDS | HELD },
        { "GadgetText, disabled", WORDS | GRAY },
        { "wider", WIDER },
    };
    static const struct { const char *name; ULONG place; } places[] = {
        { "no place", 0 }, { "PLACETEXT_IN", PLACETEXT_IN }, { "PLACETEXT_LEFT", PLACETEXT_LEFT },
        { "PLACETEXT_RIGHT", PLACETEXT_RIGHT }, { "PLACETEXT_ABOVE", PLACETEXT_ABOVE },
        { "PLACETEXT_BELOW", PLACETEXT_BELOW },
    };
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    g_block.tf_Message.mn_Node.ln_Name = (char *)"v1mark.font";
    g_block.tf_Message.mn_Node.ln_Type = NT_FONT;
    g_block.tf_YSize = g_block.tf_XSize = 8;
    g_block.tf_Flags = FPF_ROMFONT | FPF_DESIGNED;
    g_block.tf_Baseline = 6;
    g_block.tf_BoldSmear = 1;
    g_block.tf_LoChar = 32;
    g_block.tf_HiChar = 127;
    g_block.tf_CharData = g_bits;
    g_block.tf_Modulo = 1;
    g_block.tf_CharLoc = g_loc;
    for (i = 0; i < 97; i++)
        g_loc[i] = 8;
    AddFont(&g_block);
    g_scr = OpenScreenTags(NULL, SA_DisplayID, 0x29000, SA_Depth, 3, SA_Width, 640, SA_Height, 200, SA_Pens, (ULONG)dri,
                           SA_Font, (ULONG)&g_topaz, SA_Title, (ULONG)"ownimage", TAG_END);
    if (!g_scr)
        return 20;
    g_win = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 120, WA_CustomScreen, (ULONG)g_scr,
                           WA_SmartRefresh, TRUE, WA_Borderless, TRUE, WA_Activate, TRUE, TAG_END);
    g_vi = GetVisualInfoA(g_scr, NULL);
    if (!g_win || !g_vi)
        return 20;

    probe_s("--- BUTTON_KIND\n");
    for (i = 0; i < (WORD)(sizeof(cases) / sizeof(cases[0])); i++)
        change(cases[i].name, BUTTON_KIND, 24, 10, cases[i].what, NULL);
    probe_s("--- CHECKBOX_KIND\n");
    change("GadgetRender", CHECKBOX_KIND, 26, 11, RENDER, NULL);
    change("both, selected", CHECKBOX_KIND, 26, 11, RENDER | SELECT | HELD, NULL);
    probe_s("--- CYCLE_KIND\n");
    change("GadgetRender", CYCLE_KIND, 40, 12, RENDER, cy);
    change("both, selected", CYCLE_KIND, 40, 12, RENDER | SELECT | HELD, cy);
    probe_s("--- MX_KIND\n");
    change("GadgetRender of the first", MX_KIND, 17, 7, RENDER, mx);
    probe_s("--- labels of buttons\n");
    for (i = 0; i < 6; i++)
    {
        label(places[i].name, BUTTON_KIND, places[i].place, 0);
        probe_s("NG_HIGHLABEL, ");
        label(places[i].name, BUTTON_KIND, places[i].place | NG_HIGHLABEL, 0);
    }
    probe_s("underscore, ");
    label("PLACETEXT_IN", BUTTON_KIND, PLACETEXT_IN, '_');
    probe_s("underscore, NG_HIGHLABEL, ");
    label("PLACETEXT_RIGHT", BUTTON_KIND, PLACETEXT_RIGHT | NG_HIGHLABEL, '_');
    probe_s("--- labels of others\n");
    label("CHECKBOX_KIND", CHECKBOX_KIND, PLACETEXT_RIGHT, '_');
    label("CHECKBOX_KIND, NG_HIGHLABEL", CHECKBOX_KIND, PLACETEXT_RIGHT | NG_HIGHLABEL, '_');
    label("CYCLE_KIND", CYCLE_KIND, PLACETEXT_RIGHT, 0);
    label("CYCLE_KIND, NG_HIGHLABEL", CYCLE_KIND, PLACETEXT_RIGHT | NG_HIGHLABEL, 0);
    label("SCROLLER_KIND, NG_HIGHLABEL", SCROLLER_KIND, PLACETEXT_RIGHT | NG_HIGHLABEL, 0);

    FreeVisualInfo(g_vi);
    CloseWindow(g_win);
    CloseScreen(g_scr);
    RemFont(&g_block);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
