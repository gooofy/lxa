/*
 * Probe (Phase 281): proportional gadgets in a window border, active and
 * inactive: the pens of one row and one column through each, run-length
 * encoded, on screens with SA_Pens (also with a pen of its own for each purpose),
 * without (3.1 gives these the old pens), with one plane, like the Workbench
 * screen and on that.  The same gadgets inside the
 * window for comparison.  Knobs: AUTOKNOB, and in some runs an image of pen 3.
 * Where such an image stands for pots of a free and of a locked axis.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <exec/memory.h>
#include <graphics/modeid.h>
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
static UWORD *g_bits;       /* chip memory */
static struct Image g_own = {0, 0, 6, 4, 2, NULL, 3, 0, NULL};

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
    if (!(pflags & AUTOKNOB))
        g_g[i].GadgetRender = &g_own;
    g_pi[i].Flags = pflags;
    g_pi[i].VertBody = g_pi[i].HorizBody = 0x8000;
    if (i < 2)
        g_g[i].NextGadget = &g_g[i + 1];
}

#ifndef SAID
#define SAID TRUE       /* the gadgets say which border they are in */
#endif

static void run(const char *name, UWORD pflags)
{
    struct Window *o;

    probe_s(name); probe_ch('\n');
    prop(0, -13, 13, 10, -30, GFLG_RELRIGHT | GFLG_RELHEIGHT, SAID ? GACT_RIGHTBORDER : 0, FREEVERT | pflags);
    prop(1, 40, -7, -140, 6, GFLG_RELBOTTOM | GFLG_RELWIDTH, SAID ? GACT_BOTTOMBORDER : 0, FREEHORIZ | pflags);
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

static void looks(const char *screen)
{
    P_SECTION(screen);
    run("new look", AUTOKNOB | PROPNEWLOOK);
    run("new look, no border", AUTOKNOB | PROPNEWLOOK | PROPBORDERLESS);
    run("old look", AUTOKNOB);
    run("old look, no border", AUTOKNOB | PROPBORDERLESS);
    run("new look, own knob", PROPNEWLOOK);
    run("new look, no border, own knob", PROPNEWLOOK | PROPBORDERLESS);
    run("old look, own knob", 0);
}

/* the box of what is drawn in pen 3 in gadget 2 */
static void image_box(const char *name)
{
    WORD x, y, x0 = 999, y0 = 999, x1 = -1, y1 = -1;

    for (y = 0; y < g_g[2].Height; y++)
        for (x = 0; x < g_g[2].Width; x++)
            if (ReadPixel(g_w->RPort, g_g[2].LeftEdge + x, g_g[2].TopEdge + y) == 3)
            {
                x0 = x < x0 ? x : x0;
                x1 = x > x1 ? x : x1;
                y0 = y < y0 ? y : y0;
                y1 = y > y1 ? y : y1;
            }
    probe_ch(' '); probe_s(name); probe_ch('=');
    probe_dec(x0); probe_ch(','); probe_dec(y0); probe_ch('-'); probe_dec(x1); probe_ch(','); probe_dec(y1);
}

static void places(const char *name, UWORD pflags)
{
    static const UWORD pots[] = {0, 0x8000, 0xffff};
    struct Image was = g_own;
    WORD h, v;

    /* along a locked axis 3.1 leaves the image where it says it is */
    g_own.LeftEdge = g_own.TopEdge = 0;

    probe_s(name); probe_ch('\n');
    prop(2, 60, 20, 80, 60, 0, 0, pflags);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, 240, WA_Height, 110,
                         WA_Gadgets, &g_g[2], TAG_END);
    for (v = 0; v < 3; v++)
    {
        probe_s("  VertPot "); probe_hex(pots[v], 4); probe_ch(':');
        for (h = 0; h < 3; h++)
        {
            NewModifyProp(&g_g[2], g_w, NULL, pflags, pots[h], pots[v], 0x4000, 0x4000, 1);
            Delay(1);
            image_box(h == 0 ? "HorizPot 0" : h == 1 ? "0x8000" : "0xffff");
        }
        probe_ch('\n');
    }
    CloseWindow(g_w);
    g_own = was;
}

int main(void)
{
    static UWORD pens[] = {(UWORD)~0};
    static UWORD own[] = {4, 5, 6, 7, 8, 9, 10, 3, 11, 12, 13, 14, (UWORD)~0};
    static UWORD same[] = {4, 5, 6, 7, 8, 8, 10, 0, 11, 12, 13, 14, (UWORD)~0};
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase || !(g_bits = AllocMem(16, MEMF_CHIP)))
        return 20;
    for (i = 0; i < 8; i++)
        g_bits[i] = 0xffff;
    g_own.ImageData = g_bits;
#ifdef SAID_BY_PLACE
    g_s = LockPubScreen("Workbench");
    looks("Workbench");
    UnlockPubScreen(NULL, g_s);
#else
    g_s = OpenScreenTags(NULL, SA_LikeWorkbench, TRUE, SA_Depth, 2, SA_Pens, pens, SA_Title, "S", TAG_END);
    looks("SA_Pens");
    P_SECTION("SA_Pens, places of an own knob");
    places("FREEVERT", FREEVERT);
    places("FREEHORIZ", FREEHORIZ);
    places("FREEHORIZ | FREEVERT", FREEHORIZ | FREEVERT);
    places("neither", 0);
    places("FREEVERT, new look", FREEVERT | PROPNEWLOOK);
    places("FREEHORIZ, no border", FREEHORIZ | PROPBORDERLESS);
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 4, SA_Pens, own, SA_Title, "S", TAG_END);
    looks("SA_Pens, all different");
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 4, SA_Pens, same, SA_Title, "S", TAG_END);
    looks("SA_Pens, FILLPEN is SHADOWPEN");
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 2, SA_Title, "S", TAG_END);
    looks("no pens");
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 2, SA_DetailPen, 2, SA_BlockPen, 3,
                         SA_Title, "S", TAG_END);
    looks("no pens, SA_DetailPen 2, SA_BlockPen 3");
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 1, SA_Title, "S", TAG_END);
    looks("no pens, one plane");
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_LikeWorkbench, TRUE, SA_Title, "S", TAG_END);
    looks("SA_LikeWorkbench");
    CloseScreen(g_s);
    g_s = LockPubScreen("Workbench");
    looks("Workbench");
    UnlockPubScreen(NULL, g_s);
#endif
    FreeMem(g_bits, 16);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
