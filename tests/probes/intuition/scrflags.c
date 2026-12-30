/*
 * Probe (Task S12j): a program writes into Screen.Flags of its own hires screen.
 * Asm-Pro does, to get the output window of a command on it: SHOWTITLE | WBENCHSCREEN
 * before, SHOWTITLE | CUSTOMSCREEN after.  SCREENHIRES is gone then, but the screen
 * is as wide as before: the resolution, and the images of the gadgets of windows,
 * stay those of a hires screen; the right border and the places of the gadgets do
 * not, so that they hang over the edge.  And while the type is
 * WBENCHSCREEN, a window for the Workbench opens on it.
 *
 * Not looked at: LockPubScreen(NULL), which finds no screen then on 3.1.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/intuitionbase.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static struct Screen *g_own = NULL;

static void which(const char *what, struct Screen *s)
{
    probe_s(what);
    probe_s(": ");
    probe_s(!s ? "none\n" : s == g_own ? "its own\n" : "another\n");
}

static void gadgets(struct Window *w)
{
    struct Gadget *g;

    for (g = w->FirstGadget; g; g = g->NextGadget)
        if (g->GadgetType & GTYP_SYSGADGET)
        {
            struct Image *im = (struct Image *)g->GadgetRender;

            probe_s("  type "); probe_hex(g->GadgetType & GTYP_SYSTYPEMASK, 2);
            probe_s(": at "); probe_dec(g->LeftEdge); probe_s(","); probe_dec(g->TopEdge);
            probe_s(", "); probe_dec(g->Width); probe_s("x"); probe_dec(g->Height);
            if (im)
            {
                probe_s(", image "); probe_dec(im->Width); probe_s("x"); probe_dec(im->Height);
            }
            probe_ch('\n');
        }
}

static void look(const char *title, UWORD flags)
{
    struct DrawInfo *dri;
    struct Window *w;
    struct NewWindow nw = {0};

    P_SECTION(title);
    if (flags)
        g_own->Flags = flags;
    dri = GetScreenDrawInfo(g_own);
    P_LONG("resolution x", dri->dri_Resolution.X);
    P_LONG("resolution y", dri->dri_Resolution.Y);
    FreeScreenDrawInfo(g_own, dri);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_own, WA_Left, 20, WA_Top, 20, WA_Width, 300, WA_Height, 100,
                       WA_MinWidth, 100, WA_MinHeight, 50,
                       WA_MaxWidth, 500, WA_MaxHeight, 150, WA_CloseGadget, TRUE, WA_DepthGadget, TRUE,
                       WA_SizeGadget, TRUE, WA_DragBar, TRUE, WA_Title, (ULONG)"x", TAG_DONE);
    if (!w)
        return;
    P_LONG("left border", w->BorderLeft);
    P_LONG("right border", w->BorderRight);
    P_LONG("bottom border", w->BorderBottom);
    gadgets(w);
    CloseWindow(w);

    nw.Width = 200; nw.Height = 50; nw.DetailPen = nw.BlockPen = 0xff;
    nw.Flags = WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH;
    nw.Type = WBENCHSCREEN;
    w = OpenWindow(&nw);
    if (w)
    {
        which("a window for the Workbench is on", w->WScreen);
        CloseWindow(w);
    }
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    g_own = OpenScreenTags(NULL, SA_DisplayID, PAL_MONITOR_ID | HIRES_KEY, SA_Depth, 2, SA_Width, 640, SA_Height, 256,
                           SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"own", TAG_DONE);
    if (!g_own)
        return 20;
    P_HEX("flags at first", g_own->Flags);
    look("as opened", 0);
    look("SHOWTITLE | CUSTOMSCREEN", SHOWTITLE | CUSTOMSCREEN);
    look("SHOWTITLE | WBENCHSCREEN", SHOWTITLE | WBENCHSCREEN);
    look("CUSTOMSCREEN again", SHOWTITLE | CUSTOMSCREEN);
    CloseScreen(g_own);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
