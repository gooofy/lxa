/*
 * Probe (Phase 294): Text() in a color font in bitmaps of the graphics board: pens of
 * screens with 8, 4 and 2 planes, colors of a screen with 16 bits.
 *
 * rdd: profile rtg
 */
#define LXA_P96_INLINES
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/intuition_protos.h>
#include <lxa_p96.h>
#include "../colorfont.h"

struct Library *GfxBase, *IntuitionBase;
struct Library *P96Base = NULL;

static WORD deep;               /* the screen has colors, not pens */

static void row(struct RastPort *rp, WORD y)
{
    static UBYTE pens[32];
    struct RastPort one = *rp;
    WORD x;

    probe_ch(' ');
    if (deep)
        for (x = 0; x < 22; x++)
        {
            ULONG c = p96ReadPixel(rp, cf_left + x, cf_top + y) & 0xffffff;

            probe_ch(x ? '.' : ' ');
            cf_hex((c >> 20 & 15) << 8 | (c >> 12 & 15) << 4 | (c >> 4 & 15), 3);
        }
    else if ((one.BitMap = AllocBitMap(32, 1, 8, 0, NULL)))
    {
        ReadPixelLine8(rp, cf_left, cf_top + y, 22, pens, &one);       /* ReadPixel() is slow there */
        for (x = 0; x < 22; x++)
            cf_hex(pens[x], 2);
        WaitBlit();
        FreeBitMap(one.BitMap);
    }
}

static void part(struct Screen *s, const char *what, UBYTE pen, UBYTE mask, UBYTE style, WORD y)
{
    struct RastPort rp;
    WORD mode;

    InitRastPort(&rp);
    rp.BitMap = s->RastPort.BitMap;
    SetFont(&rp, &cf.ctf_TF);
    SetSoftStyle(&rp, style, 7);
    SetBPen(&rp, 4);
    P_SECTION(what);
    for (mode = 0; mode < 8; mode++)
    {
        probe_s(cf_modes[mode]);
        cf_draw(&rp, 0, pen, mode, mask, 1, 5);
        row(&rp, y);
        cf_draw(&rp, 7, pen, mode, mask, 1, 5);
        row(&rp, y);
        probe_ch('\n');
    }
}

static void screen(const char *name, ULONG id, WORD w, WORD h, WORD depth)
{
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Depth, depth, SA_Width, w, SA_Height, h,
                                      SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    WORD i;

    probe_s("== "); probe_s(name); probe_s(s ? "\n" : ": no screen\n");
    if (!s)
        return;
    deep = depth > 8;
    for (i = 0; i < (deep ? 256 : 1 << depth); i++)
        SetRGB32(&s->ViewPort, i, (ULONG)(i & 15) << 28 | 0x08000000, (ULONG)(i >> 4) << 28 | 0x08000000,
                 (ULONG)(15 - (i & 15)) << 28 | 0x08000000);
    cf.ctf_Depth = 8;
    part(s, "font 8, pen 6", 6, 0xff, 0, 0);
    part(s, "font 8, pen 0", 0, 0xff, 0, 0);
    part(s, "font 8, pen 6, Mask 06", 6, 0x06, 0, 0);
    cf.ctf_Depth = 3;
    part(s, "font 3, pen 9", 9, 0xff, 0, 0);
    part(s, "font 3, pen 6, underlined", 6, 0xff, FSF_UNDERLINED, 6);
    part(s, "font 3, pen 6, all styles", 6, 0xff, 7, 6);
    if (deep)
    {
        /* BltBitMap() from planes into some planes of colors */
        struct BitMap *bm = AllocBitMap(32, 1, 8, BMF_CLEAR, NULL);
        static const UBYTE minterms[] = { 0xc0, 0x60, 0xe0, 0x80, 0x30, 0x50 };

        P_SECTION("BltBitMap(), Mask 06");
        for (i = 0; bm && i < 6; i++)
        {
            struct RastPort rp;
            WORD p;

            for (p = 0; p < 8; p++)
                ((UWORD *)bm->Planes[p])[0] = cf_planes[p][0][0];
            InitRastPort(&rp);
            rp.BitMap = s->RastPort.BitMap;
            SetAPen(&rp, 7);
            RectFill(&rp, cf_left, cf_top, cf_left + 63, cf_top);
            BltBitMap(bm, 0, 0, rp.BitMap, cf_left, cf_top, 20, 1, minterms[i], 0x06, NULL);
            WaitBlit();
            cf_hex(minterms[i], 2);
            row(&rp, 0);
            probe_ch('\n');
        }
        if (bm)
            FreeBitMap(bm);
    }
    CloseScreen(s);
}

int main(void)
{
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    P96Base = OpenLibrary(P96NAME, 2);
    if (!GfxBase || !IntuitionBase || !P96Base)
        return 20;
    cf_make(CF_ROWS, 5);
    cf_left = 101;              /* the pointer is at 0,0 */
    cf_top = 50;
    screen("8 planes", 0x50041000, 800, 600, 8);
    screen("4 planes", 0x50041000, 800, 600, 4);
    screen("2 planes", 0x50041000, 800, 600, 2);
    screen("16 bits", 0x50031100, 640, 480, 16);
    RemFont(&cf.ctf_TF);
    CloseLibrary(P96Base);
    CloseLibrary(IntuitionBase);
    CloseLibrary(GfxBase);
    return 0;
}
