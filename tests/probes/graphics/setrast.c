/*
 * Probe (Phase 281): SetRast() in a layer fills that layer only, and which
 * attributes of the RastPort it obeys (write mask, draw mode, area pattern,
 * outline), with and without a layer.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/layers.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase;
struct Library *LayersBase;

static struct BitMap *bm;
static struct RastPort all;

static void ps_kv(const char *name, LONG v)
{
    probe_ch(' ');
    probe_s(name);
    probe_ch('=');
    probe_dec(v);
}

static void show(const char *label, struct RastPort *rp)
{
    WORD x, y;

    probe_s(label);
    ps_kv("fg", rp->FgPen);
    ps_kv("bg", rp->BgPen);
    ps_kv("ol", rp->AOlPen);
    ps_kv("dm", rp->DrawMode);
    ps_kv("mask", rp->Mask);
    ps_kv("x", rp->cp_x);
    probe_ch('\n');
    for (y = 1; y < 32; y += 5) {
        probe_s("  ");
        for (x = 1; x < 64; x += 3)
            probe_ch('0' + ReadPixel(&all, x, y));
        probe_ch('\n');
    }
}

static void fill(void)
{
    all.Mask = 0xff;
    SetAPen(&all, 5);
    SetDrMd(&all, JAM2);
    RectFill(&all, 0, 0, 63, 31);
}

static void run(struct RastPort *rp, struct Layer *l, const char *name)
{
    static UWORD pat[] = { 0xf0f0, 0x0f0f };
    struct Region *r;
    struct Rectangle rect = { 4, 3, 20, 12 };

    P_SECTION(name);
    SetAPen(rp, 6);
    SetBPen(rp, 2);
    Move(rp, 3, 4);
    fill();
    SetRast(rp, 3);
    show("plain", rp);
    fill();
    SetRast(rp, 0);
    show("pen 0", rp);
    fill();
    rp->Mask = 2;
    SetRast(rp, 2);
    show("mask 2, pen 2", rp);
    rp->Mask = 0xff;
    fill();
    SetDrMd(rp, COMPLEMENT);
    SetRast(rp, 3);
    show("COMPLEMENT", rp);
    fill();
    SetDrMd(rp, JAM2 | INVERSVID);
    SetRast(rp, 3);
    show("INVERSVID", rp);
    SetDrMd(rp, JAM2);
    fill();
    SetAfPt(rp, pat, 1);
    SetRast(rp, 3);
    show("area pattern", rp);
    SetAfPt(rp, NULL, 0);
    fill();
    SetOPen(rp, 1);
    SetRast(rp, 3);
    show("outline", rp);
    BNDRYOFF(rp);
    if (!l)
        return;
    r = NewRegion();
    OrRectRegion(r, &rect);
    InstallClipRegion(l, r);
    fill();
    SetRast(rp, 3);
    show("clip region", rp);
    InstallClipRegion(l, NULL);
    DisposeRegion(r);
    ScrollLayer(0, l, 5, 5);
    fill();
    SetRast(rp, 3);
    show("scrolled layer", rp);
}

/* a layer that shows 32 x 16 pixels of a 128 x 64 SuperBitMap */
static void super(struct Layer_Info *li, const char *name, WORD sx, WORD sy, UBYTE mask, BOOL covered)
{
    struct BitMap *sb = AllocBitMap(128, 64, 3, BMF_CLEAR, NULL);
    struct Layer *l, *top = NULL;
    struct RastPort s;
    struct Region *r = NULL;
    struct Rectangle rect = { 4, 3, 20, 12 };
    WORD x, y;

    InitRastPort(&s);
    s.BitMap = sb;
    SetRast(&s, 5);
    SetRast(&all, 0);
    l = CreateUpfrontLayer(li, bm, 8, 4, 39, 19, LAYERSUPER | LAYERSMART, sb);
    if (covered)
        top = CreateUpfrontLayer(li, bm, 24, 10, 63, 31, LAYERSMART, NULL);
    if (!sx)
        show("created", l->rp);
    if (sx || sy)
        ScrollLayer(0, l, sx, sy);
    if (mask == 0) {                    /* with a clip region */
        r = NewRegion();
        OrRectRegion(r, &rect);
        InstallClipRegion(l, r);
    } else
        l->rp->Mask = mask;
    SetRast(l->rp, 3);
    show(name, l->rp);
    if (r) {
        InstallClipRegion(l, NULL);
        DisposeRegion(r);
    }
    for (x = 0; x < 2; x++) {
        probe_s(x ? " after SyncSBitMap()\n" : " SuperBitMap\n");
        for (y = 2; y < 64; y += 6) {
            WORD i;

            probe_s("  ");
            for (i = 1; i < 128; i += 4)
                probe_ch('0' + ReadPixel(&s, i, y));
            probe_ch('\n');
        }
        SyncSBitMap(l);
    }
    if (top)
        DeleteLayer(0, top);
    DeleteLayer(0, l);
    FreeBitMap(sb);
}

int main(void)
{
    struct Layer_Info *li;
    struct Layer *l, *top;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    bm = AllocBitMap(64, 32, 3, BMF_CLEAR, NULL);
    InitRastPort(&all);
    all.BitMap = bm;
    run(&all, NULL, "no layer");
    li = NewLayerInfo();
    l = CreateUpfrontLayer(li, bm, 8, 4, 55, 27, LAYERSIMPLE, NULL);
    run(l->rp, l, "simple layer");
    DeleteLayer(0, l);
    l = CreateUpfrontLayer(li, bm, 8, 4, 55, 27, LAYERSMART, NULL);
    top = CreateUpfrontLayer(li, bm, 30, 10, 63, 20, LAYERSMART, NULL);
    run(l->rp, l, "smart layer, partly covered");
    DeleteLayer(0, top);
    show("uncovered", l->rp);
    DeleteLayer(0, l);
    P_SECTION("super bitmap layer");
    super(li, "at the corner", 0, 0, 0xff, FALSE);
    super(li, "scrolled", 20, 10, 0xff, FALSE);
    super(li, "scrolled, partly covered", 20, 10, 0xff, TRUE);
    super(li, "scrolled, mask 2", 20, 10, 2, FALSE);
    super(li, "clip region", 20, 10, 0, FALSE);
    return 0;
}
