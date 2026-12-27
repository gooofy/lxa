/*
 * Probe: ReadPixelLine8()/WritePixelLine8() and the array functions without a
 * layer: many starts and widths inside of a word, write masks, and that a row
 * takes no longer than on AmigaOS 3.1, which converts it as a whole.  With
 * any argument the raw microseconds are printed.
 */
#include <devices/timer.h>
#include <clib/timer_protos.h>
#include <inline/timer.h>
#include "gfxprobe.h"

struct Device *TimerBase;
static int raw;
static UBYTE row[336];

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

    for (p = 0; p < b->bm.Depth; p++)
        for (y = 0; y < b->bm.Rows; y++)
            s = sum(s, (UBYTE *)b->bm.Planes[p] + y * b->bm.BytesPerRow, b->bm.BytesPerRow);
    return s;
}

static void fill(WORD w, WORD seed)
{
    WORD i;

    for (i = 0; i < w; i++)
        row[i] = (UBYTE)(i * 7 + seed + (i >> 3));
}

static void values(const char *label, UBYTE mask)
{
    struct gp_bm a, t;
    struct RastPort ra, rt;
    ULONG got = 0, line = 0;
    WORD x, w;

    if (!gp_alloc(&a, 64, 24, 4) || !gp_alloc(&t, 64, 1, 4)) {
        P_STR(label, "no memory");
        return;
    }
    gp_rp(&ra, &a);
    gp_rp(&rt, &t);
    SetRast(&ra, 5);
    SetRast(&rt, 0);
    ra.Mask = mask;
    for (x = 0; x < 24; x++) {
        w = (WORD)(1 + (x * 5) % 33);
        fill(w, x);
        WritePixelLine8(&ra, x, x, w, row, &rt);
        WaitBlit();
        w = (WORD)(1 + (x * 11) % 37);
        ReadPixelLine8(&ra, 23 - x, x, w, row, &rt);
        WaitBlit();
        got = sum(got, row, w);
        line = sum(line, (UBYTE *)t.bm.Planes[0], 8);
    }
    P_SECTION(label);
    P_HEX("bitmap", planes(&a));
    P_HEX("read", got);
    P_HEX("temporary line", line);
    gp_free(&a);
    gp_free(&t);
}

static void limit(const char *label, WORD w, WORD depth, BOOL write, ULONG most)
{
    struct gp_bm a, t;
    struct RastPort ra, rt;
    struct EClockVal t0, t1;
    ULONG freq, us;
    WORD i;

    if (!gp_alloc(&a, w, 16, depth) || !gp_alloc(&t, w, 1, depth)) {
        P_STR(label, "no memory");
        return;
    }
    gp_rp(&ra, &a);
    gp_rp(&rt, &t);
    WaitTOF();
    freq = ReadEClock(&t0);
    for (i = 0; i < 16; i++)
        if (write)
            WritePixelLine8(&ra, 0, i, w, row, &rt);
        else
            ReadPixelLine8(&ra, 0, i, w, row, &rt);
    WaitBlit();
    ReadEClock(&t1);
    us = (t1.ev_lo - t0.ev_lo) * 1000 / (freq / 1000) / 16;
    P_STR(label, us <= most ? "in time" : "too slow");
    if (raw)
        P_LONG("  us", (LONG)us);
    gp_free(&a);
    gp_free(&t);
}

int main(int argc, char **argv)
{
    struct timerequest tr;

    raw = argc > 1;
    if (OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;

    values("all planes", 0xff);
    values("write mask 6", 6);
    values("write mask 0", 0);

    /* twice of what the reference needs (956, 1431, 2420 and 6286 us) */
    P_SECTION("time of a row");
    limit("read 64x2", 64, 2, FALSE, 2000);
    limit("write 64x2", 64, 2, TRUE, 2900);
    limit("read 320x4", 320, 4, FALSE, 5000);
    limit("write 320x4", 320, 4, TRUE, 12500);

    CloseDevice((struct IORequest *)&tr);
    return 0;
}
