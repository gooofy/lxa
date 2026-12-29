/*
 * Probe (Task S12g): AreaEnd() of many polygons, small and large, with edges of
 * every slope in both directions: outlines of letters are filled this way.
 * Printed: a hash of the picture of each.
 */
#include "gfxprobe.h"

#define W 128
#define H 96
#define MAXVEC 24

static struct gp_bm g;
static struct RastPort rp;
static struct AreaInfo ai;
static struct TmpRas tr;
static WORD areabuf[MAXVEC * 5 / 2 + 2];
static ULONG seed = 1;

static WORD rnd(WORD n)
{
    seed = seed * 1103515245 + 12345;
    return (WORD)((seed >> 16) % (ULONG)n);
}

int main(int argc, char **argv)
{
    static char label[16];
    PLANEPTR tmp = AllocRaster(W + 16, H);
    WORD i, k;

    gp_args(argc, argv);
    if (!tmp || !gp_alloc(&g, W, H, 1))
        return 20;
    for (i = 0; i < 200; i++) {
        WORD n = 3 + rnd(12), size = i % 4 == 0 ? 90 : i % 4 == 1 ? 40 : 16, x = rnd(20), y = rnd(5);

        gp_clear(&g);
        InitRastPort(&rp);
        rp.BitMap = &g.bm;
        InitArea(&ai, areabuf, MAXVEC);
        rp.AreaInfo = &ai;
        InitTmpRas(&tr, tmp, RASSIZE(W + 16, H));
        rp.TmpRas = &tr;
        SetAPen(&rp, 1);
        for (k = 0; k < n; k++) {
            WORD px = x + rnd(size), py = y + rnd(size);

            if (k)
                AreaDraw(&rp, px, py);
            else
                AreaMove(&rp, px, py);
        }
        AreaEnd(&rp);
        WaitBlit();
        label[0] = '0' + i / 100;
        label[1] = '0' + i / 10 % 10;
        label[2] = '0' + i % 10;
        label[3] = 0;
        gp_hash(label, &g);
    }
    FreeRaster(tmp, W + 16, H);
    gp_free(&g);
    return 0;
}
