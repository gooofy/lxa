/*
 * Probe (Task S20): SetRGB4() and SetRGB4CM() with guns of more than 4 bits.
 * GFA-BASIC's SETCOLOR shifts the colour word, but does not mask the guns:
 * 0x0e40 arrives as 0xe, 0xe4, 0xe40.  Prints the 24 bits of the pen and what
 * GetRGB4() makes of them, on a viewport of its own that is never shown.
 */
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase;

static struct ColorMap *cm;

/* all 32 bits of the guns: the prototypes have UBYTE */
void set(LONG offset, APTR a0, ULONG pen, const ULONG *rgb);
__asm__(
    "    .text\n"
    "    .globl _set\n"
    "_set:\n"
    "    movem.l d2-d3/a5-a6,-(sp)\n"
    "    move.l _GfxBase,a6\n"
    "    move.l 20(sp),a5\n"
    "    move.l 24(sp),a0\n"
    "    move.l 32(sp),a1\n"
    "    movem.l (a1),d1-d3\n"
    "    move.l 28(sp),d0\n"
    "    add.l a6,a5\n"
    "    jsr (a5)\n"
    "    movem.l (sp)+,d2-d3/a5-a6\n"
    "    rts\n");

static void test(const char *what, LONG offset, APTR a0, const ULONG *rgb)
{
    static const ULONG black[3];
    ULONG t[3];
    int i;

    set(offset, a0, 5, black);
    set(offset, a0, 5, rgb);
    GetRGB32(cm, 5, 1, t);
    probe_s(what);
    for (i = 0; i < 3; i++)
    {
        probe_ch(' ');
        probe_hex(rgb[i], 8);
    }
    probe_s(" =");
    for (i = 0; i < 3; i++)
    {
        probe_ch(' ');
        probe_hex(t[i], 8);
    }
    probe_s(", GetRGB4() ");
    probe_hex(GetRGB4(cm, 5), 4);
    probe_ch('\n');
}

int main(void)
{
    static const ULONG guns[][3] = {
        { 0x1, 0x2, 0x3 }, { 0xf, 0xf, 0xf }, { 0xe, 0xe4, 0xe40 }, { 0xf, 0xfd, 0xfd1 }, { 0x5, 0x55, 0x554 },
        { 0x10, 0x20, 0x100 }, { 0x1f, 0x2e, 0xffff }, { 0x12345678, 0x80000000, 0xffffffff }, { 0x18, 0x81, 0x99 },
        { 0x100, 0x1000, 0x10000 }, { 0x101, 0x1002, 0x10003 }, { 0xa0f, 0x5b1, 0xc72 },
    };
    struct ViewPort vp;
    int i;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!GfxBase)
        return 20;
    InitVPort(&vp);
    cm = vp.ColorMap = GetColorMap(32);
    if (cm)
        for (i = 0; i < sizeof(guns) / sizeof(guns[0]); i++)
        {
            test("SetRGB4CM()", -630, cm, guns[i]);
            test("SetRGB4()  ", -288, &vp, guns[i]);
        }
    FreeColorMap(cm);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
