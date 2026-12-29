/*
 * area_guard - AreaEnd() writes nothing outside the TmpRas, whatever the program
 * put into its table: shapes without AreaMove(), ellipses beyond the range of a
 * WORD, points changed in the table, and shapes at random.  AmigaOS 3.1 damages
 * the memory around the TmpRas with some of them; where it does not, the probe
 * graphics/areanomove has its pictures.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/gfxmacros.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <stdio.h>

extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;

#define GUARD 8192
#define ROOM  2000              /* RASSIZE(160, 100) */
#define TABLE 12

static struct BitMap bm;
static struct RastPort rp;
static struct AreaInfo ai;
static struct TmpRas tmp;
static WORD vectors[5 * TABLE / 2 + 1];
static ULONG *block;
static int failed;

static void begin(void)
{
    InitRastPort(&rp);
    rp.BitMap = &bm;
    InitArea(&ai, vectors, TABLE);
    InitTmpRas(&tmp, (UBYTE *)block + GUARD, ROOM);
    rp.AreaInfo = &ai;
    rp.TmpRas = &tmp;
}

static void end(const char *name, LONG run)
{
    LONG i, n = 0;

    AreaEnd(&rp);
    WaitBlit();
    for (i = 0; i < (2 * GUARD + ROOM) / 4; i++) {
        if (i == GUARD / 4)
            i += ROOM / 4;
        if (block[i] != 0xa5a5a5a5) {
            block[i] = 0xa5a5a5a5;
            n++;
        }
    }
    if (n) {
        failed = 1;
        printf("FAIL: %s %ld: %ld long words written outside the TmpRas\n", name, (long)run, (long)n);
    }
}

static ULONG seed = 1;

static WORD rnd(WORD range)
{
    seed = seed * 1103515245UL + 12345;
    return (WORD)((seed >> 16) % (UWORD)range);
}

/* mostly in the bitmap, at times far away */
static WORD coord(WORD size)
{
    static const WORD far[] = { -32768, -32767, -600, -17, -1, 32767, 32752, 700 };

    return rnd(8) ? rnd(size) : far[rnd(8)];
}

int main(void)
{
    LONG i, k;

    InitBitMap(&bm, 1, 160, 100);
    bm.Planes[0] = AllocRaster(160, 100);
    block = AllocMem(2 * GUARD + ROOM, MEMF_CHIP);
    if (!bm.Planes[0] || !block) {
        printf("FAIL: not enough memory\n");
        return 20;
    }
    for (i = 0; i < (2 * GUARD + ROOM) / 4; i++)
        block[i] = 0xa5a5a5a5;

    begin();
    AreaDraw(&rp, 100, -600);
    AreaDraw(&rp, 130, -590);
    AreaDraw(&rp, 90, -580);
    end("AreaDraw above", 0);

    begin();
    AreaDraw(&rp, 100, 50);
    AreaDraw(&rp, 130, 60);
    AreaDraw(&rp, 90, 70);
    end("AreaDraw inside", 0);

    begin();
    AreaEllipse(&rp, 80, 50, 30, 20);
    AreaDraw(&rp, 130, 80);
    AreaDraw(&rp, 20, 90);
    end("AreaEllipse, AreaDraw", 0);

    begin();
    AreaEllipse(&rp, 80, 50, 30, 20);
    AreaMove(&rp, 120, 80);
    end("AreaEllipse, AreaMove", 0);

    begin();
    AreaEllipse(&rp, 32700, 50, 100, 20);
    end("ellipse beyond the right", 0);

    begin();
    AreaEllipse(&rp, 80, 32760, 10, 20);
    end("ellipse beyond the bottom", 0);

    begin();
    AreaMove(&rp, 20, 32760);
    AreaDraw(&rp, 60, 32760);
    AreaDraw(&rp, 40, 32767);
    end("triangle in the last rows", 0);

    begin();
    AreaMove(&rp, 20, 20);
    AreaDraw(&rp, 100, 20);
    AreaDraw(&rp, 100, 60);
    vectors[0] = 60;
    vectors[1] = -5;
    vectors[4] = 140;
    end("table changed", 0);

    for (i = 0; i < 600; i++) {
        begin();
        SetAPen(&rp, i & 1);
        if (i & 2)
            SetOPen(&rp, 1);
        for (k = rnd(TABLE + 2); k >= 0; k--)
            switch (rnd(5)) {
            case 0:
                AreaMove(&rp, coord(160), coord(100));
                break;
            case 1:
                AreaEllipse(&rp, coord(160), coord(100), 1 + rnd(40), 1 + rnd(40));
                break;
            default:
                AreaDraw(&rp, coord(160), coord(100));
            }
        if (!rnd(4))
            vectors[rnd(TABLE)] = coord(100);
        end("random shapes", i);
    }

    FreeMem(block, 2 * GUARD + ROOM);
    FreeRaster(bm.Planes[0], 160, 100);
    if (!failed)
        printf("PASS: area_guard all tests completed\n");
    return failed ? 20 : 0;
}
