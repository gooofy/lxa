/*
 * Probe (Task S12b): GENERIC_KIND gadgets.  The program makes a button of
 * them and puts its image, border or text in; who draws them, when, and what
 * GadTools adds.  Found with AmiBlitz 3's example gtshape, whose GTShape()
 * gadgets were not drawn.
 *
 * rdd: original look (texts in topaz 8)
 * rdd: the look is in ^  (?=.*[#o*])[.#o*]+$ under ^(label|image, label|border, text|GA_Disabled|GFLG_DISABLED)
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <exec/memory.h>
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
static ULONG g_place = PLACETEXT_RIGHT;
static UWORD *g_bits;                   /* two pictures of 16x5x2 */
static struct Image g_img = { 0, 0, 16, 5, 2, NULL, 3, 0, NULL };
static struct Image g_sel = { 1, 1, 16, 5, 2, NULL, 3, 0, NULL };
static WORD g_xy[] = { 0, 0, 15, 0, 15, 6, 0, 6, 0, 0 };
static struct Border g_border = { 0, 0, 2, 0, JAM1, 5, g_xy, NULL };
static struct IntuiText g_text = { 1, 0, JAM1, 3, 1, NULL, (UBYTE *)"T", NULL };

enum { SHAPE = 1, SELECT = 2, LINES = 4, WORDS = 8 };

static void pixels(void)
{
    WORD x, y;

    for (y = 28; y < 42; y++)
    {
        probe_s("  ");
        for (x = 14; x < 58; x++)
            probe_ch(".#o*"[ReadPixel(g_win->RPort, x, y) & 3]);
        probe_ch('\n');
    }
}

static void show(const char *name, UWORD what, UWORD flags, UWORD act, const char *text, struct TagItem *tags)
{
    struct NewGadget ng = { 20, 30, 16, 8, NULL, NULL, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;

    ng.ng_VisualInfo = GetVisualInfoA(g_scr, NULL);
    ng.ng_TextAttr = &g_topaz;
    ng.ng_Flags = g_place;
    ng.ng_GadgetText = (UBYTE *)text;
    g = CreateContext(&list);
    g = CreateGadgetA(GENERIC_KIND, g, &ng, tags);
    probe_s(name);
    if (!g)
    {
        probe_s(": no gadget\n");
        return;
    }
    probe_s(": type ");
    probe_hex(g->GadgetType, 4);
    probe_s(" flags ");
    probe_hex(g->Flags, 4);
    probe_s(" activation ");
    probe_hex(g->Activation, 4);
    probe_ch('\n');
    g->GadgetType |= GTYP_BOOLGADGET;
    g->Flags |= flags;
    g->Activation |= act;
    if (what & SHAPE)
    {
        g->Flags |= GFLG_GADGIMAGE;
        g->GadgetRender = &g_img;
    }
    if (what & SELECT)
        g->SelectRender = &g_sel;
    if (what & LINES)
        g->GadgetRender = &g_border;
    if (what & WORDS)
        g->GadgetText = &g_text;
    SetRast(g_win->RPort, 0);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    pixels();
    if (what & SELECT)
    {
        probe_s("  GT_RefreshWindow() and on, off\n");
        GT_RefreshWindow(g_win, NULL);
        pixels();
        GT_SetGadgetAttrs(g, g_win, NULL, GA_Disabled, TRUE, TAG_END);
        probe_s("  flags ");
        probe_hex(g->Flags, 4);
        probe_ch('\n');
        pixels();
    }
    RemoveGList(g_win, list, -1);
    if (what & WORDS)
        g->GadgetText = NULL;
    FreeGadgets(list);
    FreeVisualInfo(ng.ng_VisualInfo);
}

int main(void)
{
    struct TagItem dis[] = { { GA_Disabled, TRUE }, { TAG_END, 0 } };
    struct TagItem us[] = { { GT_Underscore, '_' }, { TAG_END, 0 } };
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!IntuitionBase || !GfxBase || !GadToolsBase)
        return 20;
    g_bits = AllocVec(40, MEMF_CHIP | MEMF_CLEAR);
    g_scr = LockPubScreen(NULL);
    g_win = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 120, WA_PubScreen, (ULONG)g_scr,
                           WA_SmartRefresh, TRUE, TAG_END);
    if (!g_win || !g_bits)
        return 20;
    for (i = 0; i < 5; i++)
    {
        g_bits[i] = 0x8421 << i;        /* the picture: a diagonal */
        g_bits[5 + i] = 0xf000;
        g_bits[10 + i] = 0xffff;        /* selected: a box */
    }
    g_img.ImageData = g_bits;
    g_sel.ImageData = g_bits + 10;
    g_sel.Depth = 1;
    g_sel.PlanePick = 1;

    show("nothing", 0, 0, 0, NULL, NULL);
    show("label", 0, 0, 0, "La_b", us);
    g_place = 0;
    show("label, no place", 0, 0, 0, "b", NULL);
    g_place = PLACETEXT_IN | NG_HIGHLABEL;
    show("label inside, NG_HIGHLABEL", 0, 0, 0, "b", NULL);
    g_place = PLACETEXT_RIGHT;
    show("image", SHAPE, 0, GACT_RELVERIFY, NULL, NULL);
    show("image, label", SHAPE, 0, GACT_RELVERIFY, "La_b", us);
    show("border, text", LINES | WORDS, 0, GACT_RELVERIFY, NULL, NULL);
    show("image, GADGHIMAGE", SHAPE | SELECT, GFLG_GADGHIMAGE, GACT_RELVERIFY, NULL, NULL);
    show("selected, GADGHCOMP", SHAPE, GFLG_SELECTED, GACT_TOGGLESELECT, NULL, NULL);
    show("selected, GADGHIMAGE", SHAPE | SELECT, GFLG_SELECTED | GFLG_GADGHIMAGE, GACT_TOGGLESELECT, NULL, NULL);
    show("GA_Disabled", SHAPE, 0, GACT_RELVERIFY, "Lab", dis);
    show("GFLG_DISABLED", SHAPE, GFLG_DISABLED, GACT_RELVERIFY, "Lab", NULL);

    CloseWindow(g_win);
    UnlockPubScreen(NULL, g_scr);
    FreeVec(g_bits);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
