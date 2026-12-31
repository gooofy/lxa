/*
 * Probe: the corner of a window with a size gadget.  Where the window has a
 * wide right border, its inner line goes on over the left column of the size
 * gadget's image (seen where the image has another pen there: two colours, the
 * old look).  Borders of several widths, active and not active.
 * rdd: original look (prints the system gadgets, pixel by pixel)
 * rdd: the look is in ^  (?!([0-3])\1{27})[0-3]+$
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct PropInfo pi[2];
static struct Image knob[2];
static struct Gadget prop[2];

static void border_gadget(WORD i, WORD right, WORD bottom)
{
    struct Gadget *g = &prop[i];

    memset(&pi[i], 0, sizeof(pi[i]));
    pi[i].Flags = (right ? FREEVERT : FREEHORIZ) | AUTOKNOB | PROPNEWLOOK | PROPBORDERLESS;
    pi[i].VertBody = pi[i].HorizBody = 0xffff;
    memset(g, 0, sizeof(*g));
    g->LeftEdge = right ? 3 - right : 72;
    g->TopEdge = right ? 40 : 3 - bottom;
    g->Width = right ? right - 4 : 8;
    g->Height = right ? 6 : bottom - 4;
    g->Flags = right ? GFLG_RELRIGHT : GFLG_RELBOTTOM;
    g->Activation = right ? GACT_RIGHTBORDER : GACT_BOTTOMBORDER;
    g->GadgetType = GTYP_PROPGADGET;
    g->GadgetRender = &knob[i];
    g->SpecialInfo = &pi[i];
}

static void corner(struct Screen *s, struct Window *w, const char *name)
{
    WORD x, y;

    probe_s(name);
    probe_ch('\n');
    for (y = w->Height - 24; y < w->Height; y++) {
        probe_s("  ");
        for (x = w->Width - 32; x < w->Width; x++)
            probe_dec(ReadPixel(&s->RastPort, w->LeftEdge + x, w->TopEdge + y));
        probe_ch('\n');
    }
}

static void window(struct Screen *s, WORD right, WORD bottom, ULONG where)
{
    struct Window *w, *other;

    if (right)
        border_gadget(0, right, 0);
    if (bottom)
        border_gadget(1, 0, bottom);
    prop[0].NextGadget = right && bottom ? &prop[1] : NULL;
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 20, WA_Top, 20, WA_Width, 100, WA_Height, 60,
                       WA_SizeGadget, TRUE, where, TRUE, WA_MinWidth, 60, WA_DragBar, TRUE,
                       right || bottom ? WA_Gadgets : TAG_IGNORE, (ULONG)&prop[right ? 0 : 1],
                       WA_Activate, TRUE, TAG_END);
    if (!w)
        return;
    probe_s("gadgets' borders");
    ps_kv("right", right);
    ps_kv("bottom", bottom);
    probe_s(where == WA_SizeBRight ? " size gadget right:" : where == WA_SizeBBottom ? " size gadget bottom:" : ":");
    ps_kv("BorderRight", w->BorderRight);
    ps_kv("BorderBottom", w->BorderBottom);
    probe_ch('\n');
    Delay(10);
    corner(s, w, "active");
    other = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 300, WA_Top, 100, WA_Width, 100,
                           WA_Height, 50, WA_Activate, TRUE, TAG_END);
    Delay(10);
    corner(s, w, "not active");
    if (other)
        CloseWindow(other);
    CloseWindow(w);
}

static void look(const char *name, WORD depth, const UWORD *pens)
{
    struct Screen *s;

    P_SECTION(name);
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, depth, SA_DisplayID, 0x8000,
                       SA_Title, (ULONG)"S", pens ? SA_Pens : TAG_IGNORE, (ULONG)pens, TAG_END);
    if (!s)
        return;
    window(s, 0, 0, WA_SizeBBottom);
    window(s, 0, 0, WA_SizeBRight);
    window(s, 12, 0, WA_SizeBBottom);
    window(s, 18, 0, WA_SizeBBottom);
    window(s, 24, 0, WA_SizeBBottom);
    window(s, 18, 14, WA_SizeBBottom);
    window(s, 0, 14, WA_SizeBRight);
    CloseScreen(s);
}

int main(void)
{
    static const UWORD defpens[] = { (UWORD)~0 };
    static const UWORD other[] = { 1, 0, 0, 1, 0, 0, 1, 1, 0, (UWORD)~0 };
    static const UWORD noshine[] = { 0, 1, 1, 0, 1, 1, 0, 0, 1, (UWORD)~0 };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    look("two colours, default pens", 1, defpens);
    look("two colours, other pens", 1, other);
    look("two colours, shine like the background", 1, noshine);
    look("four colours, old look", 2, NULL);
    look("four colours, new look", 2, defpens);
    return 0;
}
