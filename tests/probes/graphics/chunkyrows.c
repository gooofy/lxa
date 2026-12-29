/*
 * Probe: WriteChunkyPixels() and the PixelArray8 functions with layers: draw
 * modes, write mask, a bitmap edge, a layer that others cover (smart and
 * simple refresh), a clip region, and that a block takes no longer than on
 * AmigaOS 3.1, which converts whole rows.  With any argument the raw
 * microseconds are printed.
 */
#include <devices/timer.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <graphics/regions.h>
#include <clib/layers_protos.h>
#include <inline/layers.h>
#include <clib/timer_protos.h>
#include <inline/timer.h>
#include "gfxprobe.h"

struct Library *LayersBase;
struct Device *TimerBase;
static int raw;
static UBYTE block[320 * 32];

static ULONG sum(ULONG s, const UBYTE *p, WORD n)
{
    while (n--)
        s = (s << 5) + (s >> 27) + *p++;
    return s;
}

static ULONG planes(struct gp_bm *b)
{
    ULONG s = 0;
    WORD p, y;

    WaitBlit();
    for (p = 0; p < b->bm.Depth; p++)
        for (y = 0; y < b->bm.Rows; y++)
            s = sum(s, (UBYTE *)b->bm.Planes[p] + y * b->bm.BytesPerRow, b->bm.BytesPerRow);
    return s;
}

static void fill(void)
{
    LONG i;

    for (i = 0; i < (LONG)sizeof(block); i++)
        block[i] = (UBYTE)(i * 7 + (i >> 3));
}

static void modes(void)
{
    static const UBYTE m[] = { JAM1, JAM2, COMPLEMENT, JAM1 | INVERSVID, JAM2 | INVERSVID };
    struct gp_bm a;
    struct RastPort rp;
    WORD i;

    P_SECTION("draw modes");
    if (!gp_alloc(&a, 64, 16, 4))
        return;
    for (i = 0; i < 5; i++) {
        gp_rp(&rp, &a);
        SetRast(&rp, 5);
        SetAPen(&rp, 3);
        SetBPen(&rp, 6);
        SetDrMd(&rp, m[i]);
        fill();
        WriteChunkyPixels(&rp, 3, 2, 45, 13, block, 48);
        P_HEX("bitmap", planes(&a));
        P_LONG("  pens", rp.FgPen * 256 + rp.BgPen);
    }
    P_SECTION("write mask");
    for (i = 0; i < 16; i += 5) {
        gp_rp(&rp, &a);
        SetRast(&rp, 5);
        rp.Mask = (UBYTE)i;
        WriteChunkyPixels(&rp, 9, 2, 40, 13, block, 40);
        P_HEX("bitmap", planes(&a));
    }
    gp_free(&a);
}

static void layered(const char *label, LONG flags, BOOL region)
{
    struct gp_bm a, t;
    struct Layer_Info *li = NewLayerInfo();
    struct Layer *l, *over, *under;
    struct RastPort rt;
    struct Region *reg = NULL;
    struct Rectangle r;
    WORD x, w;
    ULONG s = 0;

    P_SECTION(label);
    if (!li || !gp_alloc(&a, 128, 48, 4) || !gp_alloc(&t, 128, 1, 4))
        return;
    gp_rp(&rt, &t);
    l = CreateUpfrontLayer(li, &a.bm, 10, 5, 109, 42, flags, NULL);
    under = CreateBehindLayer(li, &a.bm, 0, 0, 127, 47, LAYERSIMPLE, NULL);
    over = CreateUpfrontLayer(li, &a.bm, 41, 12, 77, 25, LAYERSIMPLE, NULL);
    if (!l || !over || !under)
        return;
    if (region) {
        reg = NewRegion();
        r.MinX = 7; r.MinY = 3; r.MaxX = 60; r.MaxY = 20;
        OrRectRegion(reg, &r);
        r.MinX = 71; r.MinY = 10; r.MaxX = 90; r.MaxY = 30;
        OrRectRegion(reg, &r);
        InstallClipRegion(l, reg);
    }
    SetRast(l->rp, 2);
    fill();
    for (x = -3; x < 100; x += 21)
        for (w = 1; w < 60; w += 19)
            if (x >= 0)
                WriteChunkyPixels(l->rp, x, (x + w) & 31, x + w - 1, ((x + w) & 31) + 3, block, 64);
    P_HEX("chunky", planes(&a));
    fill();
    WritePixelArray8(l->rp, 5, 2, 90, 33, block, &rt);
    P_HEX("array", planes(&a));
    for (x = 0; x < 100; x += 13) {
        for (w = 0; w < 128; w++)
            block[w] = 0;
        ReadPixelLine8(l->rp, x, (x >> 2) + 3, 100 - x, block, &rt);
        WaitBlit();
        s = sum(s, block, 100 - x);
    }
    P_HEX("read", s);
    DeleteLayer(0, over);
    P_HEX("uncovered", planes(&a));
    if (reg)
        InstallClipRegion(l, NULL);
    DeleteLayer(0, l);
    DeleteLayer(0, under);
    if (reg)
        DisposeRegion(reg);
    DisposeLayerInfo(li);
    gp_free(&a);
    gp_free(&t);
}

/* planes that are not there: NULL is all 0, -1 all 1 */
static void ones(void)
{
    struct gp_bm a, t;
    struct RastPort rp, rt;
    PLANEPTR second, third;

    P_SECTION("planes NULL and -1");
    if (!gp_alloc(&a, 64, 8, 4) || !gp_alloc(&t, 64, 1, 4))
        return;
    gp_rp(&rp, &a);
    gp_rp(&rt, &t);
    fill();
    WriteChunkyPixels(&rp, 0, 0, 63, 7, block, 64);
    WaitBlit();
    second = a.bm.Planes[1];
    third = a.bm.Planes[2];
    a.bm.Planes[1] = NULL;
    a.bm.Planes[2] = (PLANEPTR)-1;
    memset(block, 0x77, 64);
    ReadPixelLine8(&rp, 3, 2, 20, block, &rt);
    WaitBlit();
    P_BYTES("ReadPixelLine8", block, 20);
    memset(block, 0x77, 64);
    ReadPixelArray8(&rp, 3, 2, 18, 3, block, &rt);
    WaitBlit();
    P_BYTES("ReadPixelArray8", block, 40);
    a.bm.Planes[1] = second;
    a.bm.Planes[2] = third;
    gp_free(&a);
    gp_free(&t);
}

static void limit(const char *label, WORD w, WORD what, ULONG most)
{
    struct gp_bm a, t;
    struct Layer_Info *li = NewLayerInfo();
    struct Layer *l;
    struct RastPort rt;
    struct EClockVal t0, t1;
    ULONG freq, us;

    if (!li || !gp_alloc(&a, 352, 48, 4) || !gp_alloc(&t, 352, 1, 4))
        return;
    gp_rp(&rt, &t);
    l = CreateUpfrontLayer(li, &a.bm, 5, 5, 340, 42, LAYERSMART, NULL);
    if (!l)
        return;
    WaitTOF();
    freq = ReadEClock(&t0);
    if (what == 0)
        WriteChunkyPixels(l->rp, 3, 2, w + 2, 33, block, w);
    else if (what == 1)
        WritePixelArray8(l->rp, 3, 2, w + 2, 33, block, &rt);
    else
        ReadPixelArray8(l->rp, 3, 2, w + 2, 33, block, &rt);
    WaitBlit();
    ReadEClock(&t1);
    us = (t1.ev_lo - t0.ev_lo) * 1000 / (freq / 1000);
    P_STR(label, us <= most ? "in time" : "too slow");
    if (raw)
        P_LONG("  us", (LONG)us);
    DeleteLayer(0, l);
    DisposeLayerInfo(li);
    gp_free(&a);
    gp_free(&t);
}

int main(int argc, char **argv)
{
    struct timerequest tr;

    raw = argc > 1;
    LayersBase = OpenLibrary((CONST_STRPTR)"layers.library", 0);
    if (!LayersBase || OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;

    modes();
    layered("smart refresh", LAYERSMART, FALSE);
    layered("simple refresh", LAYERSIMPLE, FALSE);
    layered("clip region", LAYERSMART, TRUE);

    ones();
    P_SECTION("time of 32 rows");
    /* twice of what the reference needs (57, 378, 45, 217, 47 and 96 ms) */
    limit("chunky 16", 16, 0, 115000);
    limit("chunky 320", 320, 0, 760000);
    limit("write 16", 16, 1, 90000);
    limit("write 320", 320, 1, 440000);
    limit("read 16", 16, 2, 95000);
    limit("read 320", 320, 2, 190000);

    CloseDevice((struct IORequest *)&tr);
    CloseLibrary(LayersBase);
    return 0;
}
