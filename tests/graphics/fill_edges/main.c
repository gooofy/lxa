/*
 * RectFill() compared with a simple loop: every left edge from 0 to 31 with
 * every width from 1 to 100 (so every right edge, too), plain, with a pattern and
 * with a multicolour one (AreaPtSz < 0), in each draw mode, with changing pens, write
 * masks and numbers of planes, and with planes at addresses that can be divided by 4
 * and by 2 only.  The whole bitmap is compared, so nothing outside of the rectangle
 * may change either.  It passes on AmigaOS 3.1.
 *
 * Without arguments, as on the reference, whose time is limited, it leaves out the
 * left edges from 16 on and most widths above 33.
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
#include <clib/dos_protos.h>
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
#define WHOLE  (SIZE + 2 * GUARD + 2)   /* a multiple of 4 */

static UWORD g_pattern[4] = { 0x8421, 0xf00f, 0x1234, 0xffff };
static UWORD g_multi[DEPTH * 2] = { 0x8421, 0xf00f, 0x3333, 0x0ff0, 0x1234, 0xfedc };  /* two rows a plane */
static UBYTE *g_mem[DEPTH];
static UBYTE g_want[DEPTH][WHOLE] __attribute__((aligned(4)));
static UBYTE g_noise[1024] __attribute__((aligned(4)));

/* what RectFill() is to do, a byte of a plane at a time */
static void model(struct RastPort *rp, int depth, int x0, int y0, int x1, int y1)
{
    BOOL complement = (rp->DrawMode & COMPLEMENT) != 0, invers = (rp->DrawMode & INVERSVID) != 0;
    int i, y, p, q = 0;

    for (p = 0; p < depth; p++) {
        UBYTE fg = (rp->FgPen >> p) & 1 ? 0xff : 0, bg = (rp->BgPen >> p) & 1 ? 0xff : 0;

        if (!(rp->Mask & (1 << p)))
            continue;
        for (y = y0; y <= y1; y++) {
            UBYTE *b = g_want[p] + GUARD + y * BPR;
            /* a multicolour pattern is one for each plane that is drawn in */
            UWORD pattern = !rp->AreaPtrn ? 0xffff : rp->AreaPtSz < 0 ? g_multi[q * 2 + (y & 1)] : g_pattern[y & 3];

            if (invers)
                pattern = ~pattern;
            for (i = x0 >> 3; i <= x1 >> 3; i++) {
                UBYTE in = 0xff, on = i & 1 ? pattern : pattern >> 8, to;

                if (i == x0 >> 3)
                    in &= 0xff >> (x0 & 7);
                if (i == x1 >> 3)
                    in &= 0xff << (7 - (x1 & 7));
                if (complement)
                    to = b[i] ^ on;
                else
                    to = (on & fg) | (~on & ((rp->DrawMode & JAM2) ? bg : b[i]));
                b[i] = (b[i] & ~in) | (to & in);
            }
        }
        q++;
    }
}

static BOOL same(const void *a, const void *b)
{
    const ULONG *x = a, *y = b;
    int n;

    for (n = WHOLE / 4; n && *x == *y; n--, x++, y++)
        ;
    return n == 0;
}

static int g_lefts = 16, g_step = 9;   /* widths above 33 */

static BOOL compare(struct RastPort *rp, struct BitMap *bm, int shift)
{
    int left, width, p, n = 0;

    for (p = 0; p < DEPTH; p++)
        bm->Planes[p] = g_mem[p] + GUARD + shift;
    for (left = 0; left < g_lefts; left++)
        for (width = 1; width <= 100; width += width < 33 ? 1 : g_step, n++) {
            int depth = 1 + n % DEPTH, y0 = n % ROWS, y1 = y0 + (n / 3) % (ROWS - y0);

            bm->Depth = depth;
            SetAPen(rp, (n / 4) & 15);
            SetBPen(rp, (n / 64) & 15);
            rp->Mask = n % 5 ? 0xff : g_noise[n & 1023];
            for (p = 0; p < DEPTH; p++) {
                const UBYTE *noise = g_noise + ((n * 7 + p * 101) % (sizeof(g_noise) - WHOLE) & ~3);

                CopyMem((APTR)noise, g_want[p], WHOLE);
                CopyMem((APTR)noise, g_mem[p] + shift, WHOLE);
            }
            RectFill(rp, left, y0, left + width - 1, y1);
            WaitBlit();
            model(rp, depth, left, y0, left + width - 1, y1);
            for (p = 0; p < DEPTH; p++)
                if (!same(g_mem[p] + shift, g_want[p])) {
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

    if (argc > 2) {
        g_lefts = 32;
        g_step = 1;
    }

    for (i = 0; i < sizeof(g_noise); i++) {
        seed = seed * 1103515245UL + 12345;
        g_noise[i] = (UBYTE)(seed >> 16);
    }
    InitBitMap(&bm, DEPTH, BPR * 8, ROWS);
    for (i = 0; i < DEPTH; i++)
        if (!(g_mem[i] = AllocMem(WHOLE + 4, MEMF_CHIP)))
            return 20;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    for (m = 0; m < sizeof(modes) / sizeof(modes[0]); m++)
        for (pattern = 0; pattern < 3; pattern++)
            for (shift = 0; shift < 4; shift += 2) {
                SetDrMd(&rp, modes[m].mode);
                SetAfPt(&rp, pattern == 2 ? g_multi : pattern ? g_pattern : NULL, pattern == 2 ? -1 : pattern ? 2 : 0);
                printf("%s: %s%s, planes at a multiple of %d\n", compare(&rp, &bm, shift) ? "PASS" : "FAIL",
                       modes[m].name, pattern == 2 ? " with a multicolour pattern" : pattern ? " with a pattern" : "", shift ? 2 : 4);
                fflush(stdout);
                Delay(2);       /* others have their turn on the reference */
            }
    for (i = 0; i < DEPTH; i++)
        FreeMem(g_mem[i], WHOLE + 4);
    if (argc > 2 && !fast(atoi(argv[1]), atoi(argv[2])))
        return 20;
    puts("PASS: the end");
    return 0;
}
