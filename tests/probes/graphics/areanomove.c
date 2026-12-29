/*
 * Probe (Task S12g): shapes with a vertex that no AreaMove() set, and moves
 * without lines.  Printed: the results of the calls,
 * the picture, and whether anything around the TmpRas was written.  The shapes
 * with which 3.1 itself writes there are in tests/graphics/area_guard.
 */
#include "gfxprobe.h"

#define GUARD 24000
#define ROOM  2000              /* RASSIZE(160, 100) */

static struct gp_bm g;
static struct RastPort rp;
static struct AreaInfo ai;
static struct TmpRas tmp;
static WORD vectors[60];
static UBYTE *block;

static void begin(const char *name, WORD max)
{
    LONG i;

    gp_section(name);
    for (i = 0; i < 2 * GUARD + ROOM; i++)
        block[i] = 0xa5;
    for (i = 0; i < 60; i++)
        vectors[i] = 0;
    gp_clear(&g);
    gp_rp(&rp, &g);
    InitArea(&ai, vectors, max);
    InitTmpRas(&tmp, block + GUARD, ROOM);
    rp.AreaInfo = &ai;
    rp.TmpRas = &tmp;
    SetAPen(&rp, 1);
    SetDrMd(&rp, JAM1);
}

static void end(void)
{
    LONG i, n = 0, first = 0, last = 0;

    P_LONG("AreaEnd", AreaEnd(&rp));
    WaitBlit();
    gp_hash("picture", &g);
    for (i = 0; i < 2 * GUARD + ROOM; i++) {
        if (i == GUARD)
            i += ROOM;
        if (block[i] != 0xa5) {
            if (!n++)
                first = i - GUARD;
            last = i - GUARD;
        }
    }
    P_LONG("bytes written outside the TmpRas", n);
    if (n) {
        P_LONG("  first", first);
        P_LONG("  last", last);
    }
}

int main(int argc, char **argv)
{
    gp_args(argc, argv);
    if (!gp_alloc(&g, 160, 100, 2) || !(block = AllocMem(2 * GUARD + ROOM, MEMF_CHIP))) {
        probe_s("not enough memory\n");
        return 20;
    }

    /* AreaDraw() after an ellipse goes on at the last AreaMove() */
    begin("triangle, AreaEllipse, AreaDraw", 20);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaEllipse(&rp, 80, 50, 60, 40);
    AreaDraw(&rp, 110, 70);
    end();

    begin("triangle, AreaEllipse, AreaDraw twice", 20);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaEllipse(&rp, 80, 50, 60, 40);
    AreaDraw(&rp, 110, 70);
    AreaDraw(&rp, 50, 60);
    end();

    begin("triangle, AreaEllipse, AreaDraw three times", 20);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaEllipse(&rp, 80, 50, 60, 40);
    AreaDraw(&rp, 110, 70);
    AreaDraw(&rp, 50, 75);
    AreaDraw(&rp, 40, 50);
    end();

    begin("the same with an outline", 20);
    SetOPen(&rp, 2);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaEllipse(&rp, 80, 50, 60, 40);
    AreaDraw(&rp, 110, 70);
    AreaDraw(&rp, 50, 75);
    AreaDraw(&rp, 40, 50);
    end();

    begin("two ellipses after the triangle, AreaDraw twice", 20);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaEllipse(&rp, 30, 70, 20, 20);
    AreaEllipse(&rp, 80, 50, 60, 40);
    AreaDraw(&rp, 110, 70);
    AreaDraw(&rp, 50, 60);
    end();

    begin("a triangle after it", 20);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaEllipse(&rp, 80, 50, 60, 40);
    AreaDraw(&rp, 110, 70);
    AreaDraw(&rp, 50, 60);
    AreaMove(&rp, 110, 20);
    AreaDraw(&rp, 140, 30);
    AreaDraw(&rp, 120, 60);
    end();

    /* moves without lines, single points, a full table */
    begin("AreaMove alone", 20);
    AreaMove(&rp, 80, 50);
    end();

    begin("AreaMove alone, outline", 20);
    SetOPen(&rp, 2);
    AreaMove(&rp, 80, 50);
    end();

    begin("AreaMove, AreaDraw to the same point", 20);
    AreaMove(&rp, 80, 50);
    AreaDraw(&rp, 80, 50);
    end();

    begin("triangle, AreaMove", 20);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaMove(&rp, 120, 80);
    end();

    begin("triangle, AreaMove, outline", 20);
    SetOPen(&rp, 2);
    AreaMove(&rp, 60, 20);
    AreaDraw(&rp, 100, 30);
    AreaDraw(&rp, 70, 45);
    AreaMove(&rp, 120, 80);
    end();

    begin("AreaMove, AreaEllipse", 20);
    AreaMove(&rp, 10, 10);
    AreaEllipse(&rp, 80, 50, 30, 20);
    end();

    begin("AreaEllipse alone", 20);
    AreaEllipse(&rp, 80, 50, 30, 20);
    end();

    begin("more vectors than room", 4);
    P_LONG("AreaMove", AreaMove(&rp, 10, 10));
    P_LONG("AreaDraw 1", AreaDraw(&rp, 100, 20));
    P_LONG("AreaDraw 2", AreaDraw(&rp, 90, 80));
    P_LONG("AreaDraw 3", AreaDraw(&rp, 10, 10));
    P_LONG("AreaDraw 4", AreaDraw(&rp, 150, 95));
    P_LONG("AreaEllipse", AreaEllipse(&rp, 80, 50, 30, 20));
    P_LONG("Count", ai.Count);
    end();

    FreeMem(block, 2 * GUARD + ROOM);
    gp_free(&g);
    return 0;
}
