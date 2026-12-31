/*
 * Probe (Phase 294): Text() in color fonts of 1 to 4 and 8 planes, in bitmaps of 1 to 4, 6 and 8,
 * as in graphics/colorfontdepth, but only as a hash for each draw mode, over four pens
 * and two grounds: also a ctf_FgColor that the font does not have, and Mask.
 */
#include "../colorfont.h"

struct Library *GfxBase;

int main(void)
{
    static const UBYTE masks[] = { 0x01, 0x06, 0xf0 }, fonts[] = { 1, 2, 3, 4, 8 };
    static const UBYTE depths[] = { 1, 2, 3, 4, 6, 8 };
    WORD d, f, depth, mode, i, k, back;
    struct RastPort rp;

    if (!(GfxBase = OpenLibrary((STRPTR)"graphics.library", 39)))
        return 20;
    cf_make(2, 1);
    for (d = 0; d < 6; d++)
    {
        depth = depths[d];
        InitRastPort(&rp);
        if (!(rp.BitMap = AllocBitMap(64, 2, depth, BMF_CLEAR, NULL)))
            break;
        SetFont(&rp, &cf.ctf_TF);
        SetBPen(&rp, 4);
        for (f = 0; f < 5; f++)
        {
            WORD font = fonts[f];
            UBYTE pens[4], colors[4];

            pens[0] = 0; pens[1] = 6; pens[2] = 0xff; pens[3] = (UBYTE)(1 << depth);
            colors[0] = 0; colors[1] = 1; colors[2] = (UBYTE)((1 << font) - 1); colors[3] = 0xfe;
            cf.ctf_Depth = font;
            for (i = 0; i < 4; i++)
            {
                cf.ctf_FgColor = colors[i];
                probe_s("font "); probe_dec(font); probe_s(", bitmap "); probe_dec(depth);
                probe_s(", color "); probe_dec(colors[i]); probe_ch(':');
                for (mode = 0; mode < 8; mode++)
                {
                    ULONG h = 0;

                    for (k = 0; k < 4; k++)
                        for (back = 0; back < 2; back++)
                        {
                            cf_draw(&rp, back ? 0xff : 0, pens[k], mode, 0xff, 1, 1);
                            h = cf_hash(rp.BitMap, h);
                        }
                    probe_ch(' ');
                    cf_hex(h, 8);
                }
                probe_ch('\n');
            }
            cf.ctf_FgColor = 1;
            for (i = 0; i < 3 && (font == 1 || font == 3 || font == 8); i++)
            {
                probe_s("  Mask "); cf_hex(masks[i], 2); probe_ch(':');
                for (mode = 0; mode < 8; mode++)
                {
                    cf_draw(&rp, 0xa5, 6, mode, masks[i], 1, 1);
                    probe_ch(' ');
                    cf_hex(cf_hash(rp.BitMap, 0), 8);
                }
                probe_ch('\n');
            }
        }
        FreeBitMap(rp.BitMap);
    }
    RemFont(&cf.ctf_TF);
    CloseLibrary(GfxBase);
    return 0;
}
