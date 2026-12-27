/*
 * Probe: a PROPNEWLOOK proportional gadget on the RTG Workbench, enabled and
 * disabled.  The dither of its container is an area pattern: lxa's lies in
 * the ROM, and the drawing on RTG bitmaps did not see it there (Final
 * Writer's start window).
 *
 * rdd: profile rtg
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static struct Image g_knob;
static struct PropInfo g_prop;
static struct Gadget g_g;

static void show(const char *what, UWORD flags, UWORD gflags)
{
    struct Window *w;
    WORD x, y;

    memset(&g_g, 0, sizeof(g_g));
    memset(&g_prop, 0, sizeof(g_prop));
    memset(&g_knob, 0, sizeof(g_knob));
    g_prop.Flags = flags | AUTOKNOB | FREEHORIZ;
    g_prop.HorizBody = 0x4000;
    g_g.LeftEdge = 20;
    g_g.TopEdge = 20;
    g_g.Width = 32;
    g_g.Height = 10;
    g_g.Flags = gflags | GFLG_GADGIMAGE | GFLG_GADGHNONE;
    g_g.GadgetType = GTYP_PROPGADGET;
    g_g.GadgetRender = &g_knob;
    g_g.SpecialInfo = &g_prop;
    probe_s(what); probe_ch('\n');
    w = OpenWindowTags(NULL, WA_Left, 100, WA_Top, 50, WA_Width, 100, WA_Height, 60, WA_Borderless, TRUE,
                       WA_Gadgets, &g_g, TAG_END);
    if (!w)
        return;
    Delay(2);
    for (y = 19; y < 31; y++)
    {
        probe_s("  ");
        for (x = 18; x < 54; x++)
            probe_dec(ReadPixel(w->RPort, x, y));
        probe_ch('\n');
    }
    CloseWindow(w);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    show("new look", PROPNEWLOOK, 0);
    show("new look, borderless", PROPNEWLOOK | PROPBORDERLESS, 0);
    show("new look, disabled", PROPNEWLOOK, GFLG_DISABLED);
    show("old look", 0, 0);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
