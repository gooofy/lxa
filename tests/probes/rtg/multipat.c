/*
 * Probe (Task S12b): RectFill() with a multicolour pattern (AreaPtSz < 0) in a
 * bitmap of the graphics board: 16 pixels of two rows for draw modes, pens and
 * write masks.  Eight planes, so that every pattern row is given.
 *
 * rdd: profile rtg
 */
#define LXA_P96_INLINES
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <lxa_p96.h>
#include "probe.h"

struct Library *P96Base = NULL;

static UWORD pattern[16] = {
    0x8421, 0xf00f, 0x3333, 0x0ff0, 0x1234, 0xfedc, 0x5555, 0x00ff,
    0xaaaa, 0x7070, 0x0101, 0xc3c3, 0x6996, 0x9669, 0x1111, 0xffff,
};

int main(void)
{
    static const UBYTE modes[] = { JAM1, JAM2, COMPLEMENT, JAM1 | INVERSVID, JAM2 | INVERSVID, COMPLEMENT | INVERSVID };
    static const UBYTE pens[][2] = { { 255, 0 }, { 0x35, 0x82 }, { 0, 255 } };
    static const UBYTE masks[] = { 0xff, 0x56 };
    struct RastPort rp;
    UWORD m, p, k, x, y;

    P96Base = OpenLibrary(P96NAME, 2);
    if (!P96Base)
        return 0;
    InitRastPort(&rp);
    rp.BitMap = p96AllocBitMap(64, 16, 8, BMF_CLEAR, NULL, RGBFB_CLUT);
    if (!rp.BitMap)
        return 0;
    for (m = 0; m < sizeof(modes); m++)
        for (p = 0; p < 3; p++)
            for (k = 0; k < 2; k++)
            {
                rp.Mask = 0xff;
                SetAfPt(&rp, NULL, 0);
                SetDrMd(&rp, JAM1);
                SetAPen(&rp, 0x4b);
                RectFill(&rp, 0, 0, 63, 15);
                SetDrMd(&rp, modes[m]);
                SetAPen(&rp, pens[p][0]);
                SetBPen(&rp, pens[p][1]);
                rp.Mask = masks[k];
                SetAfPt(&rp, pattern, -1);
                RectFill(&rp, 16, 2, 31, 3);
                WaitBlit();
                probe_s("mode ");
                probe_dec(modes[m]);
                probe_s(" pens ");
                probe_dec(pens[p][0]);
                probe_ch(' ');
                probe_dec(pens[p][1]);
                probe_s(" mask ");
                probe_dec(masks[k]);
                for (y = 2; y < 4; y++)
                {
                    probe_s("\n ");
                    for (x = 16; x < 32; x++)
                    {
                        probe_ch(' ');
                        probe_dec(ReadPixel(&rp, x, y));
                    }
                }
                probe_ch('\n');
            }
    p96FreeBitMap(rp.BitMap);
    CloseLibrary(P96Base);
    return 0;
}
