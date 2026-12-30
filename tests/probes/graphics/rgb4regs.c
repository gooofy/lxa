/*
 * Probe (Task S21): D1 is 0 after SetRGB4(), SetRGB32(), LoadRGB4() and LoadRGB32().
 * Cluster2 sets its colours one after the other and loads only the lower half of D1
 * with the next red gun; SetRGB4() looks at all 32 bits (graphics/rgb4wide).
 */
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase = NULL;

/* the call at `offset` with a0, d0-d3; the result is D1 */
ULONG call(LONG offset, APTR a0, ULONG d0, const ULONG *d1_3, APTR a1);
__asm__(
    "    .text\n"
    "    .globl _call\n"
    "_call:\n"
    "    movem.l d2-d3/a5-a6,-(sp)\n"
    "    move.l _GfxBase,a6\n"
    "    move.l 20(sp),a5\n"
    "    add.l a6,a5\n"
    "    move.l 24(sp),a0\n"
    "    move.l 32(sp),a1\n"
    "    movem.l (a1),d1-d3\n"
    "    move.l 28(sp),d0\n"
    "    move.l 36(sp),a1\n"
    "    jsr (a5)\n"
    "    move.l d1,d0\n"
    "    movem.l (sp)+,d2-d3/a5-a6\n"
    "    rts\n");

static void test(const char *what, LONG offset, APTR a0, ULONG d0, const ULONG *guns, APTR a1)
{
    ULONG d1 = call(offset, a0, d0, guns, a1);

    probe_s(what);
    if (guns[0] != 0x55aa0004)
    {
        probe_ch(' '); probe_hex(guns[0], 8);
        probe_ch(' '); probe_hex(guns[1], 8);
        probe_ch(' '); probe_hex(guns[2], 8);
    }
    probe_s(": D1 "); probe_hex(d1, 8);
    probe_ch('\n');
}

int main(void)
{
    static const ULONG guns[][3] = {
        { 0x1, 0x2, 0x3 }, { 0xf, 0xf, 0xf }, { 0xe, 0xe4, 0xe40 }, { 0x12345678, 0x80000000, 0xffffffff },
        { 0x4c580001, 0x5000002, 0x2 },
    };
    static const ULONG other[3] = { 0x55aa0004, 0x55aa0005, 0x55aa0006 };
    static const ULONG table32[] = { 1 << 16 | 2, 0x11111111, 0x22222222, 0x33333333, 0 };
    static const UWORD table4[] = { 0x123, 0x456, 0x789, 0xabc };
    struct ViewPort vp;
    struct Screen *s;
    int i;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    if (!GfxBase || !IntuitionBase)
        return 20;
    InitVPort(&vp);
    vp.ColorMap = GetColorMap(32);
    s = OpenScreenTags(NULL, SA_Depth, 2, SA_Quiet, TRUE, TAG_DONE);
    if (!s || !vp.ColorMap)
        return 20;
    for (i = 0; i < sizeof(guns) / sizeof(guns[0]); i++)
    {
        test("SetRGB4(), not shown", -288, &vp, 5, guns[i], NULL);
        test("SetRGB4(), screen", -288, &s->ViewPort, 2, guns[i], NULL);
    }
    test("SetRGB32(), not shown", -852, &vp, 5, other, NULL);
    test("SetRGB32(), screen", -852, &s->ViewPort, 2, other, NULL);
    test("LoadRGB4(), not shown", -192, &vp, 4, other, (APTR)table4);
    test("LoadRGB4(), screen", -192, &s->ViewPort, 4, other, (APTR)table4);
    test("LoadRGB32(), not shown", -882, &vp, 0, other, (APTR)table32);
    test("LoadRGB32(), screen", -882, &s->ViewPort, 0, other, (APTR)table32);
    CloseScreen(s);
    FreeColorMap(vp.ColorMap);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
