/*
 * Probe (Phase 281): every combination of the draw mode bits JAM2 (1),
 * COMPLEMENT (2) and INVERSVID (4) in Text(), BltTemplate(), BltPattern(),
 * RectFill() with an area pattern, Draw() with a line pattern and
 * WritePixel(), over pens 0 and 1, with and without a write mask.
 * rdd: original look (prints a row of a letter, pixel by pixel)
 * rdd: the look is in (?<=^  Text )\d+$
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase;

static struct RastPort rp;
static struct TmpRas tr;
static UWORD *chip;

static void row(const char *name, WORD y, WORD n)
{
    WORD x;

    probe_s("  ");
    probe_s(name);
    probe_ch(' ');
    for (x = 0; x < n; x++)
        probe_ch('0' + ReadPixel(&rp, x, y));
    probe_ch('\n');
}

/* left half pen 0, right half pen 1 */
static void ground(WORD n)
{
    UBYTE mask = rp.Mask;

    rp.Mask = 0xff;
    SetRast(&rp, 0);
    SetAPen(&rp, 1);
    SetDrMd(&rp, JAM1);
    RectFill(&rp, n / 2, 0, n - 1, 15);
    rp.Mask = mask;
}

static void pens(WORD mode)
{
    SetAPen(&rp, 3);
    SetBPen(&rp, 2);
    SetDrMd(&rp, mode);
}

int main(void)
{
    static UWORD pat[] = { 0xf0f0, 0xf0f0 };
    WORD mode, m;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    InitRastPort(&rp);
    rp.BitMap = AllocBitMap(64, 16, 3, BMF_CLEAR, NULL);
    chip = AllocMem(256, MEMF_CHIP | MEMF_CLEAR);
    InitTmpRas(&tr, (PLANEPTR)AllocMem(256, MEMF_CHIP), 256);
    rp.TmpRas = &tr;
    chip[0] = 0xf0f0;
    for (m = 0; m < 2; m++)
        for (mode = 0; mode < 8; mode++) {
            rp.Mask = m ? 0xfd : 0xff;
            probe_s("mode ");
            probe_dec(mode);
            probe_s(m ? " mask 253" : "");
            probe_ch('\n');
            ground(32);
            pens(mode);
            Move(&rp, 0, 6);
            Text(&rp, (STRPTR)"H H ", 4);
            row("Text", 3, 32);
            ground(16);
            pens(mode);
            Move(&rp, 0, 6);
            Text(&rp, (STRPTR)"  ", 2);
            row("Text of blanks", 3, 16);
            ground(16);
            pens(mode);
            BltTemplate((PLANEPTR)chip, 0, 2, &rp, 0, 0, 16, 1);
            row("BltTemplate", 0, 16);
            ground(16);
            pens(mode);
            BltPattern(&rp, (PLANEPTR)chip, 0, 0, 15, 0, 2);
            row("BltPattern", 0, 16);
            ground(16);
            pens(mode);
            RectFill(&rp, 0, 0, 15, 3);
            row("RectFill", 0, 16);
            ground(16);
            pens(mode);
            SetAfPt(&rp, pat, 1);
            RectFill(&rp, 0, 0, 15, 3);
            row("RectFill, pattern", 0, 16);
            BltPattern(&rp, NULL, 0, 4, 15, 7, 0);
            row("BltPattern, pattern", 4, 16);
            SetAfPt(&rp, NULL, 0);
            ground(16);
            pens(mode);
            SetDrPt(&rp, 0xf0f0);
            Move(&rp, 0, 0);
            Draw(&rp, 15, 0);
            row("Draw, pattern", 0, 16);
            SetDrPt(&rp, 0xffff);
            ground(16);
            pens(mode);
            WritePixel(&rp, 2, 0);
            WritePixel(&rp, 10, 0);
            row("WritePixel", 0, 16);
        }
    return 0;
}
