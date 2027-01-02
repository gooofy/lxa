/*
 * Probe (Task V1): where TEXT_KIND and NUMBER_KIND draw a text that is wider than the
 * gadget, as the headings in a window of SnoopDos are, with and without GTTX_Clipped;
 * their pens and justification, and what a new text leaves of the old one.
 *
 * The font is the probe's own: every character but the blank is a block of 8x8 pixels.  A line gives
 * the runs of one pen in the row through the middle of the gadget (44x12 at 100,40) and
 * in the column through its second character; the window was filled with pen 6 before.
 *
 * Not looked at: GTTX_Justification for GT_SetGadgetAttrs(), which makes the text go away
 * on 3.1.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/graphics_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct Library *IntuitionBase = NULL, *GadToolsBase = NULL;

#define GROUND 6
#define X 100
#define Y 40

static struct Window *g_win;
static struct TextFont g_block;
static UWORD g_bits[8] = { 0xff00, 0xff00, 0xff00, 0xff00, 0xff00, 0xff00, 0xff00, 0xff00 };
static ULONG g_loc[97];
static struct TextAttr g_attr = { (STRPTR)"v1block.font", 8, 0, FPF_ROMFONT };
static APTR g_vi;
static UWORD g_w = 44, g_h = 12;

static void runs(const char *what, WORD x, WORD y, WORD dx, WORD dy, WORD n)
{
    WORD i, from = 0;
    LONG pen = -1, p;

    probe_s(what);
    for (i = 0; i <= n; i++)
    {
        p = i < n ? (LONG)ReadPixel(g_win->RPort, x + i * dx, y + i * dy) : -1;
        if (p == pen)
            continue;
        if (pen >= 0 && pen != GROUND)
        {
            probe_ch(' ');
            probe_dec(from + (dx ? x : y));
            probe_s("-");
            probe_dec(i - 1 + (dx ? x : y));
            probe_ch(':');
            probe_dec(pen);
        }
        pen = p;
        from = i;
    }
}

static void look(const char *name)
{
    probe_s(name);
    probe_ch(':');
    runs("", 20, Y + g_h / 2, 1, 0, 200);
    runs(" |", X + 12, 20, 0, 1, 50);
    probe_ch('\n');
}

static void show(const char *name, ULONG kind, const struct TagItem *tags, const char *name2, const struct TagItem *tags2)
{
    struct NewGadget ng = { X, Y, 44, 12, NULL, &g_attr, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;

    ng.ng_Width = g_w;
    ng.ng_Height = g_h;
    ng.ng_VisualInfo = g_vi;
    g = CreateGadgetA(kind, CreateContext(&list), &ng, (struct TagItem *)tags);
    if (!g)
    {
        probe_s(name);
        probe_s(": none\n");
        return;
    }
    SetRast(g_win->RPort, GROUND);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);
    look(name);
    if (tags2)
    {
        GT_SetGadgetAttrsA(g, g_win, NULL, (struct TagItem *)tags2);
        look(name2);
    }
    RemoveGList(g_win, list, -1);
    FreeGadgets(list);
}

static void one(const char *name, ULONG kind, Tag t1, ULONG d1, Tag t2, ULONG d2, Tag t3, ULONG d3, Tag t4, ULONG d4,
                const char *name2, Tag n1, ULONG e1, Tag n2, ULONG e2)
{
    struct TagItem tags[5], tags2[3];

    tags[0].ti_Tag = t1; tags[0].ti_Data = d1;
    tags[1].ti_Tag = t2; tags[1].ti_Data = d2;
    tags[2].ti_Tag = t3; tags[2].ti_Data = d3;
    tags[3].ti_Tag = t4; tags[3].ti_Data = d4;
    tags[4].ti_Tag = TAG_END;
    tags2[0].ti_Tag = n1; tags2[0].ti_Data = e1;
    tags2[1].ti_Tag = n2; tags2[1].ti_Data = e2;
    tags2[2].ti_Tag = TAG_END;
    show(name, kind, tags, name2, name2 ? tags2 : NULL);
}

#define NO TAG_IGNORE, 0
#define NONE NULL, NO, NO

int main(void)
{
    static UWORD pens[] = { 0, 1, 2, 3, 4, 5, 6, 0, 7, 2, 1, 2, (UWORD)~0 };
    static const char *wide = "MMMMMMMM", *small = "MM";
    static const char *just[] = { "left", "right", "centered" };
    struct Screen *scr;
    WORD i;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    if (!GfxBase || !IntuitionBase || !GadToolsBase)
        return 20;
    g_block.tf_Message.mn_Node.ln_Name = (char *)"v1block.font";
    g_block.tf_Message.mn_Node.ln_Type = NT_FONT;
    g_block.tf_YSize = 8;
    g_block.tf_Flags = FPF_ROMFONT | FPF_DESIGNED;
    g_block.tf_XSize = 8;
    g_block.tf_Baseline = 6;
    g_block.tf_BoldSmear = 1;
    g_block.tf_LoChar = 32;
    g_block.tf_HiChar = 127;
    g_block.tf_CharData = g_bits;
    g_block.tf_Modulo = 2;
    g_block.tf_CharLoc = g_loc;
    for (i = 0; i < 97; i++)
        g_loc[i] = 8;
    g_loc[0] = (8UL << 16) | 8;
    AddFont(&g_block);
    scr = OpenScreenTags(NULL, SA_Depth, 3, SA_DisplayID, 0x29000, SA_Width, 640, SA_Height, 256, SA_Pens, (ULONG)pens,
                         TAG_END);
    g_win = scr ? OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 300, WA_Height, 120, WA_CustomScreen,
                                 (ULONG)scr, WA_Borderless, TRUE, TAG_END) : NULL;
    if (!g_win)
        return 20;
    g_vi = GetVisualInfoA(scr, NULL);

    for (i = 0; i < 3; i++)
    {
        P_SECTION(just[i]);
#define J GTTX_Justification, i
        one("narrow", TEXT_KIND, GTTX_Text, (ULONG)small, J, NO, NO, NONE);
        one("wide", TEXT_KIND, GTTX_Text, (ULONG)wide, J, NO, NO, "then narrow", GTTX_Text, (ULONG)small, NO);
        one("wide, clipped", TEXT_KIND, GTTX_Text, (ULONG)wide, J, GTTX_Clipped, TRUE, NO,
            "then narrow", GTTX_Text, (ULONG)small, NO);
        one("narrow, border", TEXT_KIND, GTTX_Text, (ULONG)small, J, GTTX_Border, TRUE, NO, NONE);
        one("wide, border", TEXT_KIND, GTTX_Text, (ULONG)wide, J, GTTX_Border, TRUE, NO,
            "then narrow", GTTX_Text, (ULONG)small, NO);
        one("wide, border, clipped", TEXT_KIND, GTTX_Text, (ULONG)wide, J, GTTX_Border, TRUE, GTTX_Clipped, TRUE,
            "then narrow", GTTX_Text, (ULONG)small, NO);
        one("wide, border, GTTX_Clipped FALSE", TEXT_KIND, GTTX_Text, (ULONG)wide, J, GTTX_Border, TRUE,
            GTTX_Clipped, FALSE, NONE);
        one("narrow, pens", TEXT_KIND, GTTX_Text, (ULONG)small, J, GTTX_FrontPen, 3, GTTX_BackPen, 5,
            "then wide", GTTX_Text, (ULONG)wide, NO);
        one("number", NUMBER_KIND, GTNM_Number, 12345678, J, NO, NO, "then 12", GTNM_Number, 12, NO);
        one("number, border, clipped", NUMBER_KIND, GTNM_Number, 12345678, J, GTNM_Border, TRUE, GTNM_Clipped, TRUE,
            "then 12", GTNM_Number, 12, NO);
    }
    P_SECTION("pens");
#undef J
#define J NO
    one("front", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_FrontPen, 3, NO, NO, NONE);
    one("back", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_BackPen, 5, NO, NO, NONE);
    one("both, border", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_FrontPen, 3, GTTX_BackPen, 5, GTTX_Border, TRUE, NONE);
    one("none", TEXT_KIND, GTTX_Text, (ULONG)small, NO, NO, NO, "then both", GTTX_FrontPen, 3, GTTX_BackPen, 5);
    one("both", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_FrontPen, 3, GTTX_BackPen, 5, NO,
        "then front", GTTX_FrontPen, 4, NO);
    one("a blank", TEXT_KIND, GTTX_Text, (ULONG)"M M", NO, NO, NO, NONE);
    one("a blank, back", TEXT_KIND, GTTX_Text, (ULONG)"M M", GTTX_BackPen, 5, NO, NO,
        "then a shorter text", GTTX_Text, (ULONG)"M", NO);
    one("a blank, back, border", TEXT_KIND, GTTX_Text, (ULONG)"M M", GTTX_BackPen, 5, GTTX_Border, TRUE, NO,
        "then a shorter text", GTTX_Text, (ULONG)"M", NO);
    one("a blank", TEXT_KIND, GTTX_Text, (ULONG)"M M", NO, NO, NO, "then back", GTTX_BackPen, 5, NO);
    one("the background's pen", TEXT_KIND, GTTX_Text, (ULONG)"M M", GTTX_BackPen, 0, NO, NO, NONE);
    one("wide, clipped", TEXT_KIND, GTTX_Text, (ULONG)wide, GTTX_Clipped, TRUE, NO, NO,
        "then not clipped, same text", GTTX_Clipped, FALSE, GTTX_Text, (ULONG)wide);
    one("wide", TEXT_KIND, GTTX_Text, (ULONG)wide, NO, NO, NO, "then clipped", GTTX_Clipped, TRUE, NO);
    one("number", NUMBER_KIND, GTNM_Number, 12, GTNM_FrontPen, 3, GTNM_BackPen, 5, NO,
        "then front", GTNM_FrontPen, 4, NO);
    one("number, format", NUMBER_KIND, GTNM_Number, 12, GTNM_Format, (ULONG)"%05ld", NO, NO,
        "then another", GTNM_Format, (ULONG)"%03ld", NO);
    one("number, at most 3 digits", NUMBER_KIND, GTNM_Number, 12345, GTNM_MaxNumberLen, 3, NO, NO, NONE);
    P_SECTION("5 high");
    g_h = 5;
    one("plain", TEXT_KIND, GTTX_Text, (ULONG)small, NO, NO, NO, NONE);
    one("clipped", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_Clipped, TRUE, NO, NO, NONE);
    one("border, clipped", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_Clipped, TRUE, GTTX_Border, TRUE, NO, NONE);
    P_SECTION("4 wide");
    g_w = 4;
    g_h = 12;
    one("border, clipped", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_Clipped, TRUE, GTTX_Border, TRUE, NO, NONE);
    one("clipped", TEXT_KIND, GTTX_Text, (ULONG)small, GTTX_Clipped, TRUE, NO, NO, NONE);

    FreeVisualInfo(g_vi);
    CloseWindow(g_win);
    CloseScreen(scr);
    RemFont(&g_block);
    CloseLibrary(GadToolsBase);
    CloseLibrary(IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
