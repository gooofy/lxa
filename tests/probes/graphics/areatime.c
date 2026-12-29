/*
 * Probe (Task S12g): how long AreaEnd() takes for the page of a publisher's
 * program: a rectangle of 280x480, then a triangle and an ellipse of that size,
 * each 4 times, measured with ReadEClock().  Printed is whether it stays below a
 * limit (lxa needed 2400 ms for the rectangle); with an argument, the time itself.
 */
#include <devices/timer.h>
#include <graphics/gfxmacros.h>
#include <clib/timer_protos.h>
#include <inline/timer.h>
#include "gfxprobe.h"

struct Device *TimerBase = NULL;

int main(int argc, char **argv)
{
    static struct timerequest tr;
    static const char *names[] = { "rectangle", "triangle", "ellipse" };
    static const WORD most[] = { 100, 150, 250 };       /* ms; 3.1: 2, 2, 158 */
    static WORD vectors[50];
    struct AreaInfo ai;
    struct TmpRas tmp;
    struct RastPort rp;
    struct gp_bm g;
    PLANEPTR ras;
    WORD what, i;

    (void)argv;
    if (!gp_alloc(&g, 320, 512, 2) || !(ras = AllocRaster(320, 512)) ||
        OpenDevice((STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)&tr, 0)) {
        probe_s("not enough memory\n");
        return 20;
    }
    TimerBase = tr.tr_node.io_Device;
    InitRastPort(&rp);
    rp.BitMap = &g.bm;
    InitArea(&ai, vectors, 20);
    InitTmpRas(&tmp, ras, RASSIZE(320, 512));
    rp.AreaInfo = &ai;
    rp.TmpRas = &tmp;
    SetAPen(&rp, 3);
    SetDrMd(&rp, JAM1);

    for (what = 0; what < 3; what++) {
        struct EClockVal t0, t1;
        ULONG freq, ms;

        gp_clear(&g);
        Forbid();
        freq = ReadEClock(&t0);
        for (i = 0; i < 4; i++) {
            if (what == 2)
                AreaEllipse(&rp, 160, 250, 140, 240);
            else {
                AreaMove(&rp, 20, 10);
                AreaDraw(&rp, 299, 10);
                AreaDraw(&rp, 299, 489);
                if (what == 0)
                    AreaDraw(&rp, 20, 489);
            }
            AreaEnd(&rp);
        }
        WaitBlit();
        ReadEClock(&t1);
        Permit();
        ms = (t1.ev_lo - t0.ev_lo) / (freq / 1000);
        probe_s(names[what]);
        probe_s(ms < 4 * most[what] ? ": in time\n" : ": too slow\n");
        if (argc > 1)
            P_LONG("  ms for four", (LONG)ms);
        gp_hash(names[what], &g);
    }
    CloseDevice((struct IORequest *)&tr);
    FreeRaster(ras, 320, 512);
    gp_free(&g);
    return 0;
}
