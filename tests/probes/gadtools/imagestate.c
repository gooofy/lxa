/*
 * Probe (Task V1): what a RastPort is like after a program has drawn the image of a GadTools
 * gadget into it itself, with DrawImageState(), DrawImage() and IM_DRAW: pens, mode, style,
 * pattern, font, place.  And what is drawn with all of these set: the number of pixels of
 * each pen from 1 to 7.  The labels are in a font of the probe's own;
 * the arrow of a cycle gadget and what is in a checkbox are artwork and not counted.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <graphics/gfxmacros.h>
#include <graphics/text.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

static struct Screen *g_scr;
static struct Window *g_win;
static struct DrawInfo *g_dri;
static APTR g_vi;
static struct TextFont *g_font;
static struct TextAttr g_attr = { (STRPTR)"v1mark.font", 8, 0, FPF_ROMFONT };
static struct TextFont g_block;
static UWORD g_bits[8] = { 0xfc00, 0xfc00, 0xfc00, 0xfc00, 0xfc00, 0, 0, 0 };
static ULONG g_loc[97];
static WORD g_from = 18;        /* the first column that is counted */
static struct RastPort *g_given;
static UWORD g_dither[2] = { 0x5555, 0xaaaa };

static void field(const char *name, LONG was, LONG is)
{
    probe_ch(' ');
    probe_s(name);
    probe_ch(' ');
    if (was == is)
        probe_s("kept");
    else
        probe_dec(is);
}

enum { STATE, PLAIN, METHOD };

static void image(const char *name, struct Image *im, ULONG state, ULONG style, WORD how)
{
    static struct RastPort rp;

    if (!im)
        return;
    SetRast(g_win->RPort, 0);
    rp = *g_win->RPort;
    SetFont(&rp, g_font);
    SetAPen(&rp, 6);
    SetBPen(&rp, 5);
    SetOPen(&rp, 7);
    SetDrMd(&rp, JAM2 | COMPLEMENT);
    SetAfPt(&rp, g_dither, 1);
    SetDrPt(&rp, 0x3333);
    SetSoftStyle(&rp, style, 0xff);
    SetWriteMask(&rp, 7);
    Move(&rp, 3, 4);
    probe_s(name);
    probe_ch(':');
    {
        UBYTE before = rp.AlgoStyle;

        UWORD n[8];
        WORD x, y;

        g_given = &rp;
        if (how == STATE)
            DrawImageState(&rp, im, 20, 30, state, g_dri);
        else if (how == PLAIN)
            DrawImage(&rp, im, 20, 30);
        else
            DoMethod((Object *)im, IM_DRAW, &rp, (20UL << 16) | 30, state, g_dri);
        field("APen", 6, rp.FgPen);
        field("BPen", 5, rp.BgPen);
        field("OPen", 7, rp.AOlPen);
        field("mode", JAM2 | COMPLEMENT, rp.DrawMode);
        field("style", before, rp.AlgoStyle);
        field("area", (LONG)g_dither, (LONG)rp.AreaPtrn);
        field("areasize", 1, rp.AreaPtSz);
        field("line", 0x3333, rp.LinePtrn);
        field("font", (LONG)g_font, (LONG)rp.Font);
        field("x", 3, rp.cp_x);
        field("y", 4, rp.cp_y);
        if (g_from > 81)
        {
            probe_ch('\n');
            return;
        }
        probe_s(", pixels");
        for (x = 0; x < 8; x++)
            n[x] = 0;
        for (y = 28; y < 46; y++)
            for (x = g_from; x < 82; x++)
                n[ReadPixel(g_win->RPort, x, y) & 7]++;
        for (x = 1; x < 8; x++)
        {
            probe_ch(' ');
            probe_dec(n[x]);
        }
        probe_ch('\n');
    }
}

/* an image of the program's own class: which RastPort does it get? */
static ULONG own_image(register struct IClass *cl __asm("a0"), register Object *obj __asm("a2"), register Msg msg __asm("a1"))
{
    struct RastPort *rp = ((struct impDraw *)msg)->imp_RPort;

    if (msg->MethodID != IM_DRAW)
        return DoSuperMethodA(cl, obj, msg);
    probe_s(rp == g_given ? " [the program's RastPort]" : " [another RastPort]");
    field("APen", 6, rp->FgPen);
    field("BPen", 5, rp->BgPen);
    field("mode", JAM2 | COMPLEMENT, rp->DrawMode);
    field("area", (LONG)g_dither, (LONG)rp->AreaPtrn);
    field("font", (LONG)g_font, (LONG)rp->Font);
    probe_ch(';');
    SetAfPt(rp, NULL, 0);
    SetDrMd(rp, JAM1);
    SetAPen(rp, 4);
    RectFill(rp, 20, 30, 29, 39);
    return 1;
}

static void others(void)
{
    static struct Image plain = { 1, 1, 10, 5, 3, NULL, 0, 3, NULL };
    struct TagItem frame[] = { { IA_Width, 30 }, { IA_Height, 12 }, { IA_EdgesOnly, FALSE }, { TAG_END, 0 } };
    struct IClass *cl = MakeClass(NULL, (STRPTR)"imageclass", NULL, 0, 0);
    Object *o;

    probe_s("frameiclass\n");
    o = NewObjectA(NULL, (STRPTR)"frameiclass", frame);
    image("  normal", (struct Image *)o, IDS_NORMAL, FSF_BOLD, STATE);
    image("  IM_DRAW", (struct Image *)o, IDS_NORMAL, FSF_BOLD, METHOD);
    image("  IM_DRAW, selected", (struct Image *)o, IDS_SELECTED, FSF_BOLD, METHOD);
    DisposeObject(o);
    frame[2].ti_Data = TRUE;
    o = NewObjectA(NULL, (STRPTR)"frameiclass", frame);
    image("  edges only, IM_DRAW", (struct Image *)o, IDS_NORMAL, FSF_BOLD, METHOD);
    image("  edges only, IM_DRAW, selected", (struct Image *)o, IDS_SELECTED, FSF_BOLD, METHOD);
    DisposeObject(o);
    probe_s("struct Image\n");
    image("  normal", &plain, IDS_NORMAL, FSF_BOLD, STATE);
    /* one without a size; the layer is not locked afterwards */
    plain.Width = plain.Height = 0;
    image("  empty", &plain, IDS_NORMAL, FSF_BOLD, STATE);
    P_LONG("  locks of the layer", g_win->RPort->Layer->Lock.ss_NestCount);
    if (!cl)
        return;
    cl->cl_Dispatcher.h_Entry = (ULONG (*)())own_image;
    probe_s("a class of the program's\n");
    o = NewObjectA(cl, NULL, frame);
    image("  normal", (struct Image *)o, IDS_NORMAL, FSF_BOLD, STATE);
    DisposeObject(o);
    FreeClass(cl);
}

static void kind(const char *name, ULONG kind, struct TagItem *tags, BOOL label)
{
    struct NewGadget ng = { 20, 30, 60, 14, (STRPTR)"_A", &g_attr, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;

    ng.ng_VisualInfo = g_vi;
    if (!label)
        ng.ng_GadgetText = NULL;
    g = CreateGadgetA(kind, CreateContext(&list), &ng, tags);
    probe_s(name);
    probe_s(g && g->GadgetRender ? "\n" : ", no image\n");
    if (g && (g->Flags & GFLG_GADGIMAGE))
    {
        image("  normal", g->GadgetRender, IDS_NORMAL, 0, STATE);
        image("  normal, bold", g->GadgetRender, IDS_NORMAL, FSF_BOLD | FSF_UNDERLINED, STATE);
        image("  selected", g->GadgetRender, IDS_SELECTED, FSF_BOLD, STATE);
        image("  disabled", g->GadgetRender, IDS_DISABLED, FSF_BOLD, STATE);
        image("  DrawImage()", g->GadgetRender, IDS_NORMAL, FSF_BOLD, PLAIN);
        image("  IM_DRAW", g->GadgetRender, IDS_NORMAL, FSF_BOLD, METHOD);
        image("  IM_DRAW, selected", g->GadgetRender, IDS_SELECTED, FSF_BOLD, METHOD);
    }
    FreeGadgets(list);
}

int main(void)
{
    static STRPTR names[] = { (STRPTR)"A", (STRPTR)"B", NULL };
    struct TagItem cycle[] = { { GTCY_Labels, (ULONG)names }, { TAG_END, 0 } };
    struct TagItem under[] = { { GT_Underscore, '_' }, { TAG_END, 0 } };
    static UWORD pens[] = { 0, 1, 1, 2, 1, 3, 1, 4, 2, (UWORD)~0 };      /* 4: BACKGROUNDPEN */
    WORD i;
    struct TextAttr nine = { (STRPTR)"topaz.font", 9, 0, FPF_ROMFONT };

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
    g_block.tf_Modulo = 2;
    g_block.tf_CharLoc = g_loc;
    for (i = 0; i < 97; i++)
        g_loc[i] = 8;
    AddFont(&g_block);
    g_scr = OpenScreenTags(NULL, SA_DisplayID, 0x29000, SA_Depth, 3, SA_Width, 640, SA_Height, 200, SA_Pens,
                           (ULONG)pens, TAG_END);
    g_win = g_scr ? OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 120, WA_CustomScreen,
                                   (ULONG)g_scr, WA_Borderless, TRUE, TAG_END) : NULL;
    g_font = OpenFont(&nine);
    if (!g_win || !g_font)
        return 20;
    g_vi = GetVisualInfoA(g_scr, NULL);
    g_dri = GetScreenDrawInfo(g_scr);
    kind("button", BUTTON_KIND, NULL, TRUE);
    kind("button without a label", BUTTON_KIND, NULL, FALSE);
    kind("button, underscore", BUTTON_KIND, under, TRUE);
    g_from = 90;
    kind("checkbox", CHECKBOX_KIND, NULL, TRUE);
    g_from = 46;
    kind("cycle", CYCLE_KIND, cycle, FALSE);
    g_from = 18;
    others();
    FreeScreenDrawInfo(g_scr, g_dri);
    FreeVisualInfo(g_vi);
    CloseFont(g_font);
    CloseWindow(g_win);
    CloseScreen(g_scr);
    RemFont(&g_block);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
