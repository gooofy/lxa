/*
 * A color font for the probes graphics/colorfont* and rtg/colorfont, made in memory:
 * 'A' has all colors of cf_colors in each row, 'B' only single pixels, so that much
 * of it lies between them.  Both are 16 pixels wide, with 2 to the next letter.
 */
#ifndef LXA_PROBE_COLORFONT_H
#define LXA_PROBE_COLORFONT_H

#include <exec/memory.h>
#include <graphics/gfxmacros.h>
#include <graphics/text.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include "probe.h"

#define CF_ROWS 8

static const UBYTE cf_colors[16] = { 0, 1, 2, 3, 4, 5, 8, 9, 16, 32, 64, 128, 0x55, 0xaa, 0xfe, 0xff };
static const char *cf_modes[8] = { "JAM1", "JAM2", "COMP", "COMP|JAM2", "INV", "INV|JAM2", "INV|COMP", "all" };
static UWORD cf_planes[8][CF_ROWS][2];
static ULONG cf_loc[3] = { 16, 16UL << 16 | 16, 0 };
static struct ColorTextFont cf;
static WORD cf_left, cf_top;       /* where the pages begin */

static void cf_make(UWORD rows, UWORD baseline)
{
    struct TextFont *tf = &cf.ctf_TF;
    int p, r, i;

    for (p = 0; p < 8; p++)
        for (r = 0; r < CF_ROWS; r++)
            for (i = 0; i < 16; i++)
            {
                UBYTE color = cf_colors[(i + r) & 15];

                if (!(color >> p & 1))
                    continue;
                cf_planes[p][r][0] |= 0x8000 >> i;
                if ((i + r) % 5 == 1)
                    cf_planes[p][r][1] |= 0x8000 >> i;
            }
    tf->tf_Message.mn_Node.ln_Type = NT_FONT;
    tf->tf_Message.mn_Node.ln_Name = (char *)"probecolor.font";
    tf->tf_YSize = rows;
    tf->tf_Style = FSF_COLORFONT;
    tf->tf_Flags = FPF_DESIGNED;
    tf->tf_XSize = 18;
    tf->tf_Baseline = baseline;
    tf->tf_BoldSmear = 1;
    tf->tf_LoChar = 'A';
    tf->tf_HiChar = 'B';
    tf->tf_CharData = cf_planes[0];
    tf->tf_Modulo = 4;
    tf->tf_CharLoc = cf_loc;
    cf.ctf_Flags = CT_COLORFONT;
    cf.ctf_FgColor = 1;
    cf.ctf_Depth = 8;
    cf.ctf_High = 255;
    cf.ctf_PlanePick = 255;
    for (p = 0; p < 8; p++)
        cf.ctf_CharData[p] = cf_planes[p];
    AddFont(tf);
}

/* "AB" on a ground of the pen `back` */
static void cf_draw(struct RastPort *rp, UBYTE back, UBYTE pen, UBYTE mode, UBYTE mask, WORD x, WORD y)
{
    rp->Mask = 0xff;
    SetDrMd(rp, JAM1);
    SetAPen(rp, back);
    RectFill(rp, cf_left, cf_top, cf_left + 63, cf_top + (rp->BitMap->Rows < 14 ? rp->BitMap->Rows - 1 : 13));
    SetAPen(rp, pen);
    SetDrMd(rp, mode);
    rp->Mask = mask;
    Move(rp, cf_left + x, cf_top + y);
    Text(rp, (STRPTR)"AB", 2);
    rp->Mask = 0xff;
}

static void cf_hex(ULONG v, int digits)
{
    while (--digits >= 0)
        probe_ch("0123456789abcdef"[v >> 4 * digits & 15]);
}

/* the pens of w pixels from 0,y on (not on the graphics board); ReadPixel() is slow */
static void cf_row(struct RastPort *rp, WORD w, WORD y)
{
    const struct BitMap *bm = rp->BitMap;
    WORD x, p;

    WaitBlit();
    probe_ch(' ');
    for (x = 0; x < w; x++)
    {
        ULONG pen = 0;

        if (rp->Layer)
            pen = ReadPixel(rp, x, y);
        else
            for (p = 0; p < bm->Depth; p++)
                pen |= (ULONG)(bm->Planes[p][y * bm->BytesPerRow + (x >> 3)] >> (7 - (x & 7)) & 1) << p;
        cf_hex(pen, bm->Depth > 4 ? 2 : 1);
    }
}

/* the planes of a bitmap of the program's own, 64 pixels wide */
static ULONG cf_hash(const struct BitMap *bm, ULONG h)
{
    WORD p, y, k;

    WaitBlit();
    for (p = 0; p < bm->Depth; p++)
        for (y = 0; y < bm->Rows; y++)
        {
            const UWORD *w = (const UWORD *)(bm->Planes[p] + y * bm->BytesPerRow);

            for (k = 0; k < 4; k++)
                h = (h ^ w[k]) * 16777619UL;
        }
    return h;
}

#endif
