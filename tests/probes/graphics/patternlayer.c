/*
 * Probe (Phase 281): what an area pattern is aligned to in a window: RectFill(),
 * AreaEnd(), Flood(), BltPattern() and Intuition's ghosting, in windows at
 * different places, moved, scrolled, with a super bitmap, and partly covered.
 * 16 pixels of 4 rows at the same place of the window each time.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxmacros.h>
#include <graphics/modeid.h>
#include <string.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *LayersBase;

static struct Screen *g_s;
static UWORD *g_pat;        /* chip memory: 4 rows, all different, then the mask */

/* 16 x 4 pixels of the screen as hexadecimal rows, bit set: not pen 0 */
static void show(const char *name, struct Window *w, WORD x, WORD y)
{
    struct RastPort *rp = &g_s->RastPort;
    WORD i, j;

    x += w->WLayer->bounds.MinX;
    y += w->WLayer->bounds.MinY;
    probe_s("    ");
    probe_s(name);
    probe_ch(':');
    for (j = 0; j < 4; j++) {
        UWORD v = 0;
        for (i = 0; i < 16; i++)
            v = (v << 1) | (ReadPixel(rp, x + i, y + j) != 0);
        probe_ch(' ');
        probe_hex(v, 4);
    }
    probe_ch('\n');
}

static void fills(struct Window *w, WORD sx, WORD sy)
{
    struct RastPort *rp = w->RPort;
    static WORD buffer[50];
    struct AreaInfo ai;
    struct TmpRas tr;
    PLANEPTR ras = AllocRaster(320, 200);

    memset(buffer, 0, sizeof(buffer));
    InitArea(&ai, buffer, 10);
    InitTmpRas(&tr, ras, RASSIZE(320, 200));
    rp->AreaInfo = &ai;
    rp->TmpRas = &tr;
    SetAPen(rp, 1);
    SetBPen(rp, 0);
    SetDrMd(rp, JAM2);
    BNDRYOFF(rp);
    SetAfPt(rp, g_pat, 2);
    RectFill(rp, sx + 16, sy + 16, sx + 40, sy + 24);
    show("RectFill", w, 17, 17);
    AreaMove(rp, sx + 48, sy + 16);
    AreaDraw(rp, sx + 80, sy + 16);
    AreaDraw(rp, sx + 80, sy + 24);
    AreaDraw(rp, sx + 48, sy + 24);
    AreaEnd(rp);
    show("AreaEnd", w, 50, 17);
    BltPattern(rp, (PLANEPTR)(g_pat + 4), sx + 16, sy + 32, sx + 40, sy + 40, 4);
    show("BltPattern", w, 17, 33);
    BltPattern(rp, NULL, sx + 16, sy + 44, sx + 40, sy + 52, 0);
    show("BltPattern, no mask", w, 17, 45);
    SetAfPt(rp, NULL, 0);
    SetAPen(rp, 2);
    Move(rp, sx + 47, sy + 31);
    Draw(rp, sx + 81, sy + 31);
    Draw(rp, sx + 81, sy + 41);
    Draw(rp, sx + 47, sy + 41);
    Draw(rp, sx + 47, sy + 31);
    SetAPen(rp, 1);
    SetAfPt(rp, g_pat, 2);
    Flood(rp, 1, sx + 60, sy + 35);
    show("Flood", w, 50, 33);
    SetAfPt(rp, NULL, 0);
    rp->TmpRas = NULL;
    rp->AreaInfo = NULL;
    WaitBlit();
    FreeRaster(ras, 320, 200);
}

static struct Window *window(WORD x, WORD y, ULONG tag, ULONG value, struct Gadget *g)
{
    return OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, x, WA_Top, y, WA_Width, 120, WA_Height, 80,
                          WA_Borderless, TRUE, tag, value, WA_Gadgets, g, WA_Activate, FALSE, TAG_END);
}

static void place(WORD x, WORD y)
{
    static struct Gadget g;
    struct Window *w;

    memset(&g, 0, sizeof(g));
    g.LeftEdge = 85;
    g.TopEdge = 16;
    g.Width = 24;
    g.Height = 12;
    g.Flags = GFLG_DISABLED | GFLG_GADGHNONE;
    g.GadgetType = GTYP_BOOLGADGET;
    w = window(x, y, WA_SmartRefresh, TRUE, &g);
    probe_s("  window at ");
    probe_dec(x);
    probe_ch(',');
    probe_dec(y);
    probe_ch('\n');
    fills(w, 0, 0);
    show("ghosted gadget", w, 87, 18);
    CloseWindow(w);
}

int main(void)
{
    static UWORD pens[] = {(UWORD)~0};
    struct Window *w, *c;
    struct BitMap *bm;
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    LayersBase = OpenLibrary("layers.library", 39);
    if (!IntuitionBase || !GfxBase || !LayersBase || !(g_pat = AllocMem(64, MEMF_CHIP)))
        return 20;
    g_pat[0] = 0x8421;
    g_pat[1] = 0xc003;
    g_pat[2] = 0xff00;
    g_pat[3] = 0x1235;
    for (i = 4; i < 32; i++)
        g_pat[i] = 0xffff;
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 2, SA_Pens, pens, TAG_END);

    P_SECTION("places");
    place(16, 20);
    place(17, 20);
    place(16, 21);
    place(19, 22);
    place(27, 23);

    P_SECTION("moved, then filled again");
    w = window(16, 20, WA_SmartRefresh, TRUE, NULL);
    MoveWindow(w, 5, 3);
    Delay(5);
    fills(w, 0, 0);
    CloseWindow(w);

    P_SECTION("scrolled by 3, 2");
    w = window(16, 20, WA_SmartRefresh, TRUE, NULL);
    ScrollLayer(0, w->WLayer, 3, 2);
    fills(w, 3, 2);
    CloseWindow(w);

    P_SECTION("super bitmap");
    bm = AllocBitMap(200, 120, 2, BMF_CLEAR, NULL);
    w = window(17, 21, WA_SuperBitMap, (ULONG)bm, NULL);
    fills(w, 0, 0);
    CloseWindow(w);
    WaitBlit();
    FreeBitMap(bm);

    P_SECTION("covered while filled");
    w = window(17, 21, WA_SmartRefresh, TRUE, NULL);
    c = window(36, 40, WA_SmartRefresh, TRUE, NULL);
    fills(w, 0, 0);
    CloseWindow(c);
    Delay(5);
    show("RectFill, uncovered", w, 17, 17);
    show("AreaEnd, uncovered", w, 50, 17);
    show("BltPattern, uncovered", w, 17, 33);
    show("BltPattern, no mask, uncovered", w, 17, 45);
    show("Flood, uncovered", w, 50, 33);
    CloseWindow(w);

    CloseScreen(g_s);
    FreeMem(g_pat, 64);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
