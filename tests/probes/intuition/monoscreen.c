/*
 * Probe: a screen of two colours.  The pens it gets, and what Intuition draws
 * with them: a window with all gadgets and a scroll bar in its border, active
 * and not active, as rows of pens.
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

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

static void look(const char *name, const UWORD *pens)
{
    struct Screen *s;
    struct Window *w, *other;
    struct DrawInfo *dri;
    struct RastPort rp;
    WORD i;

    P_SECTION(name);
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000,
                       SA_Title, (ULONG)"S", pens ? SA_Pens : TAG_IGNORE, (ULONG)pens, TAG_END);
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
        rows(&rp, "the screen's bar, left", 0, 0, 24, 12);
        rows(&rp, "its right end", 600, 0, 40, 12);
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

int main(void)
{
    static const UWORD def[] = { (UWORD)~0 };
    static const UWORD some[] = { 1, 0, 0, 1, 0, 0, 1, 1, 0, (UWORD)~0 };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    look("no pens given", NULL);
    look("default pens", def);
    look("pens given", some);
    return 0;
}
