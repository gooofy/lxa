/*
 * Probe: a screen of two colours.  The pens it gets, and what Intuition draws
 * with them: a window with all gadgets and a scroll bar in its border, active
 * and not active, as rows of pens; the same window under a taller font; the
 * images of sysiclass that programs make for themselves; GadTools' check box,
 * radio buttons and scroller.
 * rdd: original look (prints the gadgets and images, pixel by pixel)
 * rdd: the look is in ^ +[0-3]{8,}$
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <libraries/gadtools.h>
#include <graphics/text.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;
struct Library *GadToolsBase;

#define W 120
#define H 50

static struct PropInfo pi;
static struct Image knob;
static struct Gadget prop;

static void rows(struct RastPort *rp, const char *label, WORD x0, WORD y0, WORD w, WORD h)
{
    WORD x, y;

    probe_s(label);
    probe_ch('\n');
    for (y = y0; y < y0 + h; y++) {
        probe_s("  ");
        for (x = x0; x < x0 + w; x++)
            probe_dec(ReadPixel(rp, x, y));
        probe_ch('\n');
    }
}

static void look(const char *name, const UWORD *pens, struct TextAttr *font)
{
    struct Screen *s;
    struct Window *w, *other;
    struct DrawInfo *dri;
    struct RastPort rp;
    WORD i;

    P_SECTION(name);
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000,
                       SA_Title, (ULONG)"S", font ? SA_Font : TAG_IGNORE, (ULONG)font, pens ? SA_Pens : TAG_IGNORE, (ULONG)pens, TAG_END);
    if (!s)
        return;
    dri = GetScreenDrawInfo(s);
    if (dri) {
        probe_s("pens:");
        for (i = 0; i < dri->dri_NumPens; i++) {
            probe_ch(' ');
            probe_dec(dri->dri_Pens[i]);
        }
        ps_kx("flags", dri->dri_Flags, 8);
        probe_ch('\n');
        FreeScreenDrawInfo(s, dri);
    }
    memset(&pi, 0, sizeof(pi));
    pi.Flags = FREEVERT | AUTOKNOB | PROPNEWLOOK | PROPBORDERLESS;
    pi.VertBody = 0x8000;
    pi.HorizBody = 0xffff;
    memset(&prop, 0, sizeof(prop));
    prop.LeftEdge = -14;
    prop.TopEdge = 12;
    prop.Width = 12;
    prop.Height = -24;
    prop.Flags = GFLG_RELRIGHT | GFLG_RELHEIGHT;
    prop.Activation = GACT_RIGHTBORDER;
    prop.GadgetType = GTYP_PROPGADGET;
    prop.GadgetRender = &knob;
    prop.SpecialInfo = &pi;
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 20, WA_Top, 20, WA_Width, W, WA_Height, H,
                       WA_Title, (ULONG)"W", WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_DragBar, TRUE,
                       WA_SizeGadget, TRUE, WA_MinWidth, 60, WA_Gadgets, (ULONG)&prop, WA_Activate, TRUE, TAG_END);
    if (w) {
        InitRastPort(&rp);
        rp.BitMap = s->RastPort.BitMap;
        Delay(10);
        rows(&rp, "the screen's bar, left", 0, 0, 24, s->BarHeight + 2);
        rows(&rp, "its right end", 600, 0, 40, s->BarHeight + 2);
        rows(&rp, "the active window", 20, 20, W, H);
        other = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 300, WA_Top, 100, WA_Width, 100,
                               WA_Height, 50, WA_Activate, TRUE, TAG_END);
        Delay(10);
        rows(&rp, "not active", 20, 20, W, H);
        if (other)
            CloseWindow(other);
        CloseWindow(w);
    }
    CloseScreen(s);
}

static struct Screen *mono(const UWORD *pens)
{
    return OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000,
                          SA_ShowTitle, FALSE, SA_Quiet, TRUE, SA_Pens, (ULONG)pens, TAG_END);
}

/* one image in three states, with the pixels around it */
static void image(struct Screen *s, struct DrawInfo *dri, const char *name, ULONG which, ULONG height)
{
    static const struct { const char *name; ULONG state; } states[] = {
        { "normal", IDS_NORMAL }, { "selected", IDS_SELECTED }, { "inactive", IDS_INACTIVENORMAL }
    };
    struct RastPort *rp = &s->RastPort;
    struct Image *im = (struct Image *)NewObject(NULL, (STRPTR)"sysiclass", SYSIA_Which, which,
                                                 SYSIA_DrawInfo, (ULONG)dri, height ? IA_Height : TAG_IGNORE,
                                                 height, TAG_END);
    WORD i;

    probe_s(name);
    if (!im) {
        probe_s(": none\n");
        return;
    }
    ps_box(im->LeftEdge, im->TopEdge, im->Width, im->Height);
    probe_ch('\n');
    for (i = 0; i < 3; i++) {
        SetRast(rp, 0);
        DrawImageState(rp, im, 4, 4, states[i].state, dri);
        rows(rp, states[i].name, 2, 3, im->Width + 3, im->Height + 2);
    }
    DisposeObject(im);
}

static void images(const char *name, const UWORD *pens)
{
    static const struct { const char *name; ULONG which; } which[] = {
        { "depth", DEPTHIMAGE }, { "zoom", ZOOMIMAGE }, { "size", SIZEIMAGE }, { "close", CLOSEIMAGE },
        { "sdepth", SDEPTHIMAGE }, { "left", LEFTIMAGE }, { "up", UPIMAGE }, { "right", RIGHTIMAGE },
        { "down", DOWNIMAGE }, { "check", CHECKIMAGE }, { "mx", MXIMAGE }
    };
    struct Screen *s;
    struct DrawInfo *dri;
    WORD i;

    P_SECTION(name);
    s = mono(pens);
    if (!s)
        return;
    dri = GetScreenDrawInfo(s);
    if (dri) {
        for (i = 0; i < (WORD)(sizeof(which) / sizeof(which[0])); i++)
            image(s, dri, which[i].name, which[i].which, 0);
        image(s, dri, "depth, 16 rows", DEPTHIMAGE, 16);
        image(s, dri, "zoom, 16 rows", ZOOMIMAGE, 16);
        image(s, dri, "close, 16 rows", CLOSEIMAGE, 16);
        image(s, dri, "sdepth, 16 rows", SDEPTHIMAGE, 16);
        FreeScreenDrawInfo(s, dri);
    }
    CloseScreen(s);
}

static void gadtools(const char *name, const UWORD *pens)
{
    static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
    static STRPTR choices[] = { (STRPTR)"a", (STRPTR)"b", NULL };
    struct Screen *s;
    struct Window *w;
    struct Gadget *list = NULL, *g;
    struct NewGadget ng;
    APTR vi;

    P_SECTION(name);
    s = mono(pens);
    if (!s)
        return;
    vi = GetVisualInfo(s, TAG_END);
    g = CreateContext(&list);
    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = &topaz8;
    ng.ng_VisualInfo = vi;
    ng.ng_LeftEdge = 4;
    ng.ng_TopEdge = 4;
    g = CreateGadget(CHECKBOX_KIND, g, &ng, GTCB_Checked, TRUE, TAG_END);
    ng.ng_LeftEdge = 40;
    g = CreateGadget(MX_KIND, g, &ng, GTMX_Labels, (ULONG)choices, GTMX_Active, 1, GTMX_Spacing, 4, TAG_END);
    ng.ng_LeftEdge = 80;
    ng.ng_Width = 60;
    ng.ng_Height = 11;
    g = CreateGadget(SCROLLER_KIND, g, &ng, GTSC_Total, 10, GTSC_Visible, 5, GTSC_Arrows, 16,
                     PGA_Freedom, LORIENT_HORIZ, TAG_END);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 0, WA_Top, 0, WA_Width, 200, WA_Height, 60,
                       WA_Borderless, TRUE, WA_Gadgets, (ULONG)list, WA_Activate, TRUE, TAG_END);
    if (w && g) {
        GT_RefreshWindow(w, NULL);
        Delay(10);
        rows(w->RPort, "check box, radio buttons", 0, 0, 76, 34);
        /* not the scroller's inside: its pens are not the screen's (Phase 259) */
        rows(w->RPort, "the scroller's arrows", 108, 0, 36, 18);
    }
    if (w)
        CloseWindow(w);
    FreeGadgets(list);
    FreeVisualInfo(vi);
    CloseScreen(s);
}

int main(void)
{
    static struct TextAttr topaz9 = { (STRPTR)"topaz.font", 9, 0, 0 };
    static const UWORD def[] = { (UWORD)~0 };
    static const UWORD some[] = { 1, 0, 0, 1, 0, 0, 1, 1, 0, (UWORD)~0 };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    look("no pens given", NULL, NULL);
    look("default pens", def, NULL);
    look("pens given", some, NULL);
    look("default pens, topaz 9", def, &topaz9);
    look("pens given, topaz 9", some, &topaz9);
    images("images, default pens", def);
    images("images, pens given", some);
    gadtools("gadtools, default pens", def);
    gadtools("gadtools, pens given", some);
    return 0;
}
