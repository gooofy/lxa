/*
 * RectFill() compared with a loop over pixels: every left edge from 0 to 31 with
 * every width from 1 to 100 (so every right edge, too; to 33 with a pattern), in each
 * draw mode, with changing pens, write masks and numbers of planes, and with
 * planes at addresses that can be divided by 4 and by 2 only.  The whole bitmap is
 * compared, so nothing outside of the rectangle may change either.  It passes on
 * AmigaOS 3.1.
 *
 * With two arguments it also fails when filling 550x50 pixels in three planes takes
 * more E clock ticks than the first, or 12x400 pixels with a pattern (what the knob
 * of a scroll bar runs in) more than the second.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/timer_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
struct Device *TimerBase;

#define DEPTH  3
#define ROWS   3
#define BPR    26               /* no multiple of 4: every second row begins between two long words */
#define SIZE   (BPR * ROWS)
#define GUARD  4

static UWORD g_pattern[4] = { 0x8421, 0xf00f, 0x1234, 0xffff };
static UBYTE *g_mem[DEPTH];
static UBYTE g_want[DEPTH][SIZE + 2 * GUARD];
static UBYTE g_noise[1024];

static void pixels(struct RastPort *rp, int depth, int x0, int y0, int x1, int y1)
{
    BOOL complement = (rp->DrawMode & COMPLEMENT) != 0, invers = (rp->DrawMode & INVERSVID) != 0;
    int x, y, p;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            BOOL on = !rp->AreaPtrn || (g_pattern[y & 3] & (0x8000 >> (x & 15)));
            UBYTE pen;

            if (invers)
                on = !on;
            if (!on && (complement || !(rp->DrawMode & JAM2)))
                continue;
            pen = on ? rp->FgPen : rp->BgPen;
            for (p = 0; p < depth; p++) {
                UBYTE *b = g_want[p] + GUARD + y * BPR + (x >> 3), bit = 0x80 >> (x & 7);

                if (!(rp->Mask & (1 << p)))
                    continue;
                if (complement)
                    *b ^= bit;
                else if (pen & (1 << p))
                    *b |= bit;
                else
                    *b &= ~bit;
            }
        }
}

static BOOL compare(struct RastPort *rp, struct BitMap *bm, int shift)
{
    int left, width, p, n = 0, widths = rp->AreaPtrn ? 33 : 100;

    for (p = 0; p < DEPTH; p++)
        bm->Planes[p] = g_mem[p] + GUARD + shift;
    for (left = 0; left < 32; left++)
        for (width = 1; width <= widths; width++, n++) {
            int depth = 1 + n % DEPTH, y0 = n % ROWS, y1 = y0 + (n / 3) % (ROWS - y0);

            bm->Depth = depth;
            SetAPen(rp, (n / 4) & 15);
            SetBPen(rp, (n / 64) & 15);
            rp->Mask = n % 5 ? 0xff : g_noise[n & 1023];
            for (p = 0; p < DEPTH; p++) {
                const UBYTE *noise = g_noise + (n * 7 + p * 101) % (sizeof(g_noise) - sizeof(g_want[0]));

                memcpy(g_want[p], noise, sizeof(g_want[0]));
                memcpy(g_mem[p] + shift, noise, sizeof(g_want[0]));
            }
            RectFill(rp, left, y0, left + width - 1, y1);
            WaitBlit();
            pixels(rp, depth, left, y0, left + width - 1, y1);
            for (p = 0; p < DEPTH; p++)
                if (memcmp(g_mem[p] + shift, g_want[p], SIZE + 2 * GUARD)) {
                    printf("  left %d width %d rows %d-%d pens %d %d mask %02x plane %d of %d\n", left, width, y0,
                           y1, rp->FgPen, rp->BgPen, (UBYTE)rp->Mask, p, depth);
                    return FALSE;
                }
        }
    return TRUE;
}

static BOOL fast(LONG plain, LONG patterned)
{
    static struct timerequest tr;
    struct BitMap bm;
    struct RastPort rp;
    struct EClockVal a, b;
    LONG best = 0x7fffffff;
    int i, mode, bar;

    if (OpenDevice((STRPTR)"timer.device", UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return FALSE;
    TimerBase = tr.tr_node.io_Device;
    InitBitMap(&bm, 3, 640, 410);
    for (i = 0; i < 3; i++)
        if (!(bm.Planes[i] = AllocRaster(640, 410)))
            return FALSE;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    SetAPen(&rp, 5);
    for (mode = JAM1; mode <= COMPLEMENT; mode++) {
        bar = mode == JAM2;
        SetDrMd(&rp, mode);
        SetAfPt(&rp, bar ? g_pattern : NULL, bar ? 1 : 0);
        for (best = 0x7fffffff, i = 0; i < 10; i++) {
            ReadEClock(&a);
            if (bar)
                RectFill(&rp, 363, 5, 374, 404);
            else
                RectFill(&rp, 3, 5, 552, 54);
            WaitBlit();
            ReadEClock(&b);
            if ((LONG)(b.ev_lo - a.ev_lo) < best)
                best = b.ev_lo - a.ev_lo;
        }
        printf("%s: %s pixels in 3 planes, mode %d: %ld ticks\n", best <= (bar ? patterned : plain) ? "PASS" : "FAIL",
               bar ? "12x400 patterned" : "550x50", mode, best);
    }
    for (i = 0; i < 3; i++)
        FreeRaster(bm.Planes[i], 640, 410);
    CloseDevice((struct IORequest *)&tr);
    return TRUE;
}

int main(int argc, char **argv)
{
    static struct { UBYTE mode; const char *name; } modes[] = {
        { JAM1, "JAM1" }, { JAM2, "JAM2" }, { COMPLEMENT, "COMPLEMENT" },
        { JAM1 | INVERSVID, "JAM1 INVERSVID" }, { JAM2 | INVERSVID, "JAM2 INVERSVID" },
    };
    struct BitMap bm;
    struct RastPort rp;
    unsigned m, i, pattern, shift;

    ULONG seed = 1;

    for (i = 0; i < sizeof(g_noise); i++) {
        seed = seed * 1103515245UL + 12345;
        g_noise[i] = (UBYTE)(seed >> 16);
    }
    InitBitMap(&bm, DEPTH, BPR * 8, ROWS);
    for (i = 0; i < DEPTH; i++)
        if (!(g_mem[i] = AllocMem(SIZE + 2 * GUARD + 4, MEMF_CHIP)))
            return 20;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    for (m = 0; m < sizeof(modes) / sizeof(modes[0]); m++)
        for (pattern = 0; pattern < 2; pattern++)
            for (shift = 0; shift < 4; shift += 2) {
                SetDrMd(&rp, modes[m].mode);
                SetAfPt(&rp, pattern ? g_pattern : NULL, pattern ? 2 : 0);
                printf("%s: %s%s, planes at a multiple of %d\n", compare(&rp, &bm, shift) ? "PASS" : "FAIL",
                       modes[m].name, pattern ? " with a pattern" : "", shift ? 2 : 4);
            }
    for (i = 0; i < DEPTH; i++)
        FreeMem(g_mem[i], SIZE + 2 * GUARD + 4);
    if (argc > 2 && !fast(atoi(argv[1]), atoi(argv[2])))
        return 20;
    puts("PASS: the end");
    return 0;
}
