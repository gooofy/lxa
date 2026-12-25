/*
 * Probe (Phase 281): proportional gadgets in a window border, active and
 * inactive: the pens of one row and one column through each, run-length
 * encoded, on a screen with the new look.  The same gadgets inside the window
 * for comparison.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *g_s;
static struct Window *g_w;
static struct Gadget g_g[3];
static struct PropInfo g_pi[3];
static struct Image g_knob[3];

static void line(const char *name, WORD x, WORD y, WORD dx, WORD dy, WORD n)
{
    LONG last = -1, run = 0, p;
    WORD i;

    probe_s("    "); probe_s(name); probe_ch(':');
    for (i = 0; i <= n; i++)
    {
        p = i < n ? (LONG)ReadPixel(&g_s->RastPort, g_w->LeftEdge + x + i * dx, g_w->TopEdge + y + i * dy) : -2;
        if (p != last && run)
        {
            probe_ch(' '); probe_dec(last);
            if (run > 1)
            {
                probe_ch('x'); probe_dec(run);
            }
            run = 0;
        }
        last = p;
        run++;
    }
    probe_ch('\n');
}

static void look(const char *what)
{
    Delay(5);
    WaitBlit();
    probe_s("  "); probe_s(what); probe_ch('\n');
    line("right, row in the knob", g_w->Width - 19, 32, 1, 0, 19);
    line("right, row in the container", g_w->Width - 19, 70, 1, 0, 19);
    line("right, column", g_w->Width - 9, 12, 0, 1, 80);
    line("bottom, column", 60, g_w->Height - 11, 0, 1, 11);
    line("bottom, row", 38, g_w->Height - 5, 1, 0, 110);
    line("inside, row in the knob", 58, 32, 1, 0, 16);
    line("inside, column", 65, 18, 0, 1, 70);
}

static void prop(WORD i, WORD x, WORD y, WORD w, WORD h, UWORD flags, UWORD activation, UWORD pflags)
{
    memset(&g_g[i], 0, sizeof(g_g[i]));
    memset(&g_pi[i], 0, sizeof(g_pi[i]));
    memset(&g_knob[i], 0, sizeof(g_knob[i]));
    g_g[i].LeftEdge = x;
    g_g[i].TopEdge = y;
    g_g[i].Width = w;
    g_g[i].Height = h;
    g_g[i].Flags = GFLG_GADGHNONE | GFLG_GADGIMAGE | flags;
    g_g[i].Activation = GACT_RELVERIFY | activation;
    g_g[i].GadgetType = GTYP_PROPGADGET;
    g_g[i].GadgetRender = &g_knob[i];
    g_g[i].SpecialInfo = &g_pi[i];
    g_pi[i].Flags = AUTOKNOB | pflags;
    g_pi[i].VertBody = g_pi[i].HorizBody = 0x8000;
    if (i < 2)
        g_g[i].NextGadget = &g_g[i + 1];
}

static void run(const char *name, UWORD pflags)
{
    struct Window *o;

    probe_s(name); probe_ch('\n');
    prop(0, -13, 13, 10, -30, GFLG_RELRIGHT | GFLG_RELHEIGHT, GACT_RIGHTBORDER, FREEVERT | pflags);
    prop(1, 40, -7, -140, 6, GFLG_RELBOTTOM | GFLG_RELWIDTH, GACT_BOTTOMBORDER, FREEHORIZ | pflags);
    prop(2, 60, 20, 10, 60, 0, 0, FREEVERT | pflags);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, 240, WA_Height, 110,
                         WA_SizeGadget, TRUE, WA_SizeBRight, TRUE, WA_SizeBBottom, TRUE, WA_DepthGadget, TRUE,
                         WA_Activate, TRUE, WA_Gadgets, g_g, TAG_END);
    look("active");
    o = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 300, WA_Top, 100, WA_Width, 40, WA_Height, 40,
                       WA_Activate, TRUE, TAG_END);
    look("inactive");
    NewModifyProp(&g_g[0], g_w, NULL, g_pi[0].Flags, 0, 0x8000, 0, 0x4000, 1);
    look("the right one moved");
    CloseWindow(o);
    CloseWindow(g_w);
}

int main(void)
{
    static UWORD pens[] = {(UWORD)~0};

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_s = OpenScreenTags(NULL, SA_LikeWorkbench, TRUE, SA_Depth, 2, SA_Pens, pens, SA_Title, "S", TAG_END);
    run("new look", PROPNEWLOOK);
    run("new look, no border", PROPNEWLOOK | PROPBORDERLESS);
    run("old look", 0);
    run("old look, no border", PROPBORDERLESS);
    CloseScreen(g_s);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
