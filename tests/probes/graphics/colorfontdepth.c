/*
 * Probe (Phase 294): Text() in color fonts of 1 to 8 planes, in bitmaps of 1 to 8:
 * which pixels JAM1 leaves out, what becomes of colors and pens that the bitmap
 * does not have, and a ctf_FgColor that the font does not have.  The other pairs are in graphics/colorfontpairs.
 */
#include "../colorfont.h"

struct Library *GfxBase;

static struct RastPort rp;

static BOOL bitmap(WORD depth)
{
    InitRastPort(&rp);
    if (!(rp.BitMap = AllocBitMap(64, 2, depth, BMF_CLEAR, NULL)))
        return FALSE;
    SetFont(&rp, &cf.ctf_TF);
    SetBPen(&rp, 4);
    return TRUE;
}

static void rows(WORD font, WORD depth)
{
    static const UBYTE pens[] = { 6, 8, 0 };
    WORD i, mode;

    if (!bitmap(depth))
        return;
    cf.ctf_Depth = font;
    for (i = 0; i < 3; i++)
    {
        probe_s("-- font "); probe_dec(font); probe_s(", bitmap "); probe_dec(depth);
        probe_s(", pen "); probe_dec(pens[i]); probe_ch('\n');
        for (mode = 0; mode < 8; mode++)
        {
            probe_s(cf_modes[mode]);
            cf_draw(&rp, 0, pens[i], mode, 0xff, 1, 1);
            cf_row(&rp, 20, 0);
            cf_draw(&rp, 0xff, pens[i], mode, 0xff, 1, 1);
            cf_row(&rp, 20, 0);
            probe_ch('\n');
        }
    }
    WaitBlit();
    FreeBitMap(rp.BitMap);
}

/* a ctf_FgColor that the font does not have, with 4 planes */
static void colors(void)
{
    static const UBYTE fonts[] = { 2, 4, 8 }, color[] = { 255, 254, 241, 16 };
    WORD f, i, mode;

    if (!bitmap(4))
        return;
    for (f = 0; f < 3; f++)
        for (i = 0; i < 4; i++)
        {
            cf.ctf_Depth = fonts[f];
            cf.ctf_FgColor = color[i];
            probe_s("-- font "); probe_dec(fonts[f]); probe_s(", bitmap 4, pen 6 for color ");
            probe_dec(color[i]); probe_ch('\n');
            for (mode = 0; mode < 8; mode++)
            {
                probe_s(cf_modes[mode]);
                cf_draw(&rp, 7, 6, mode, 0xff, 1, 1);
                cf_row(&rp, 20, 0);
                probe_ch('\n');
            }
        }
    cf.ctf_FgColor = 1;
    WaitBlit();
    FreeBitMap(rp.BitMap);
}

int main(void)
{
    if (!(GfxBase = OpenLibrary((STRPTR)"graphics.library", 39)))
        return 20;
    cf_make(2, 1);
    rows(8, 2);
    rows(8, 3);
    rows(3, 1);
    rows(3, 3);
    rows(2, 3);
    rows(2, 8);
    colors();
    RemFont(&cf.ctf_TF);
    CloseLibrary(GfxBase);
    return 0;
}
