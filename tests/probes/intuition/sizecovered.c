/*
 * Probe (Phase 281): a window is sized while another one covers a part of it,
 * then the other one goes away.  Hashes of the whole screen: covered, sized,
 * refreshed by the program (or not), uncovered.  The window has gadgets that
 * follow its size, a selected toggle, a border scroller and, in some runs, a
 * requester.
 * sizecoveredsimple, sizecoveredgzz, sizecoveredsuper, ... run the same with
 * other windows.  An argument selects runs whose pictures are dumped.
 * rdd: original look (prints hashes of the screen)
 * rdd: the look is in 0x[0-9a-f]{8}
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "graphics/gfxprobe.h"

#ifndef TYPE
#define TYPE "smart", WA_SmartRefresh, FALSE
#endif

#define W 320
#define H 200

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *g_s;
static struct Window *g_w, *g_o;
static struct gp_bm g_screen, g_super;
static struct Gadget g_g[4], g_rg;
static struct Requester g_r;
static struct PropInfo g_pi;
static struct Image g_knob;
static WORD g_xy[] = {0, 0, 29, 0, 29, 11, 0, 11, 0, 0};
static struct Border g_b = {0, 0, 1, 0, JAM1, 5, g_xy, NULL};
static struct TextAttr g_topaz = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
static struct IntuiText g_t = {1, 0, JAM1, 3, 2, &g_topaz, (UBYTE *)"OK", NULL};

static const struct { const char *name; ULONG tag; BOOL gzz; } g_type = {TYPE};
static const struct { const char *name; WORD dx, dy; } g_sizes[] = {
    {"larger", 30, 20}, {"smaller", -40, -25}, {"wider", 30, 0}, {"narrower", -40, 0},
    {"higher", 0, 20}, {"lower", 0, -25}, {"wider and lower", 30, -25}, {"zoomed", 0, 0}
};
static const struct { const char *name; WORD x, y, w, h; } g_covers[] = {
    {"corner", 120, 60, 130, 110}, {"title bar", 60, 12, 200, 40}, {"left", 5, 40, 60, 90}
};

static void hash(const char *label)
{
    WORD k;

    Delay(12);         /* the sizing is done by input.device's task */
    WaitBlit();
    for (k = 0; k < 2; k++)
        g_screen.bm.Planes[k] = g_s->RastPort.BitMap->Planes[k];
    g_screen.bm.BytesPerRow = g_s->RastPort.BitMap->BytesPerRow;
    probe_ch(' ');
    probe_s(label);
    for (k = 0; k < 2; k++) {
        probe_ch(' ');
        probe_hex(gp_plane_hash(&g_screen, k), 8);
    }
    if (gp_verbose) {
        probe_ch('\n');
        gp_dump(&g_screen);
    }
}

static void contents(void)
{
    struct RastPort *rp = g_w->RPort;
    WORD i, x = g_w->Flags & WFLG_GIMMEZEROZERO ? 2 : 8, y = g_w->Flags & WFLG_GIMMEZEROZERO ? 60 : 72;

    SetAPen(rp, 2);
    RectFill(rp, x + 60, y, x + 120, y + 6);
    SetAPen(rp, 1);
    for (i = 0; i < 3; i++) {
        Move(rp, x, y + 6 + i * 10);
        Text(rp, (STRPTR)"Contents line", 13);
    }
}

static void gadget(struct Gadget *g, WORD x, WORD y, WORD w, WORD h, UWORD flags, UWORD act, UWORD type,
                   struct Gadget *next)
{
    memset(g, 0, sizeof(*g));
    g->LeftEdge = x;
    g->TopEdge = y;
    g->Width = w;
    g->Height = h;
    g->Flags = flags;
    g->Activation = act;
    g->GadgetType = type;
    g->NextGadget = next;
    if (type != GTYP_PROPGADGET) {
        g->GadgetRender = &g_b;
        g->GadgetText = &g_t;
    }
}

static void run(WORD size, WORD cover, WORD how, BOOL requester)
{
    static WORD zoom[4] = {30, 30, 150, 80};
    static char name[120];
    BOOL gzz = g_type.gzz;

    strcpy(name, g_type.name);
    strcat(name, ", ");
    strcat(name, g_covers[cover].name);
    strcat(name, " covered, ");
    strcat(name, g_sizes[size].name);
    strcat(name, requester ? ", requester" : "");
    strcat(name, how == 0 ? ", cover closed" : how == 1 ? ", cover moved" : ", cover to the back");
    probe_s(name);
    probe_ch(':');
    gp_verbose = gp_filter && gp_contains(name, gp_filter);

    gadget(&g_g[0], 12, 20, 30, 12, 0, GACT_RELVERIFY, GTYP_BOOLGADGET, &g_g[1]);
    gadget(&g_g[1], -70, -25, 30, 12, GFLG_RELRIGHT | GFLG_RELBOTTOM, GACT_RELVERIFY, GTYP_BOOLGADGET, &g_g[2]);
    gadget(&g_g[2], -80, 20, 30, 12, GFLG_SELECTED | GFLG_RELRIGHT, GACT_TOGGLESELECT, GTYP_BOOLGADGET, &g_g[3]);
    gadget(&g_g[3], -11, 12, 8, -23, GFLG_RELRIGHT | GFLG_RELHEIGHT, GACT_RIGHTBORDER,
           gzz ? GTYP_PROPGADGET | GTYP_GZZGADGET : GTYP_PROPGADGET, NULL);
    memset(&g_pi, 0, sizeof(g_pi));
    g_pi.Flags = AUTOKNOB | FREEVERT;
    g_pi.VertBody = g_pi.VertPot = 0x4000;
    g_g[3].GadgetRender = &g_knob;
    g_g[3].GadgetText = NULL;
    g_g[3].SpecialInfo = &g_pi;
    gp_clear(&g_super);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 10, WA_Top, 15, WA_Width, 210, WA_Height, 130,
                         WA_MinWidth, 80, WA_MinHeight, 50, WA_MaxWidth, 310, WA_MaxHeight, 185,
                         WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_SizeGadget, TRUE,
                         WA_Zoom, zoom, WA_Title, "A window", WA_Activate, TRUE,
                         g_type.tag, g_type.tag == WA_SuperBitMap ? (ULONG)&g_super.bm : TRUE,
                         WA_GimmeZeroZero, gzz, WA_Gadgets, g_g, TAG_END);
    if (!g_w) {
        probe_s("no window\n");
        return;
    }
    contents();
    if (requester) {
        memset(&g_r, 0, sizeof(g_r));
        gadget(&g_rg, 5, 5, 30, 12, 0, GACT_RELVERIFY, GTYP_BOOLGADGET | GTYP_REQGADGET, NULL);
        g_r.LeftEdge = 50;
        g_r.TopEdge = 30;
        g_r.Width = 70;
        g_r.Height = 30;
        g_r.BackFill = 2;
        g_r.ReqGadget = &g_rg;
        Request(&g_r, g_w);
    }
    g_o = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, g_covers[cover].x, WA_Top, g_covers[cover].y,
                         WA_Width, g_covers[cover].w, WA_Height, g_covers[cover].h, WA_Title, "Other",
                         WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_SmartRefresh, TRUE,
                         WA_Activate, how == 1, TAG_END);
    hash("covered");
    if (g_sizes[size].dx || g_sizes[size].dy)
        SizeWindow(g_w, g_sizes[size].dx, g_sizes[size].dy);
    else
        ZipWindow(g_w);
    hash("sized");
    if (how != 2) {
        BeginRefresh(g_w);
        contents();
        EndRefresh(g_w, TRUE);
        hash("refreshed");
    }
    if (how == 0)
        CloseWindow(g_o);
    else if (how == 1)
        MoveWindow(g_o, 60, 25);
    else
        WindowToBack(g_o);
    hash("uncovered");
    if (requester) {
        EndRequest(&g_r, g_w);
        hash("without the requester");
    }
    if (how)
        CloseWindow(g_o);
    CloseWindow(g_w);
    probe_ch('\n');
}

int main(int argc, char **argv)
{
    static UWORD pens[] = {(UWORD)~0};
    WORD s, c;

    gp_args(argc, argv);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase || !gp_alloc(&g_super, W, H, 2))
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, W, SA_Height, H, SA_Depth, 2, SA_Pens, pens, SA_Title, "S", TAG_END);
    if (!g_s)
        return 20;
    InitBitMap(&g_screen.bm, 2, W, H);
    g_screen.width = W;
    g_screen.height = H;
    for (s = 0; s < 8; s++)
        for (c = 0; c < 3; c++)
            run(s, c, (WORD)((s + c) % 3), FALSE);
    for (s = 0; s < 8; s++)
        run(s, 0, (WORD)((s + 1) % 3), TRUE);
    CloseScreen(g_s);
    gp_free(&g_super);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
