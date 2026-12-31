/*
 * Probe: which pen of the DrawInfo each pixel of sysiclass's images has when
 * the DrawInfo is of a screen with one plane.  A pixel shows one bit, so each
 * image is drawn once for every bit of the pens' numbers: the pen with number
 * n is 1 in drawing b when bit b of n + 1 is set.  What was read is put
 * together again: 'A' is pen 0 (DETAILPEN), 'B' pen 1 and so on, '-' is not
 * drawn, '?' none of them.  A fifth drawing with all pens the other way round
 * checks it.  At the end the same with a bitmap of two planes, with a DrawInfo
 * that says two planes, and with one of the old look: which of them decides.
 * The table for two colors was made of the output, before SaveLook could.
 * rdd: original look (prints the images, pixel by pixel)
 * rdd: the look is in ^   (?!(.)\1*$)[-A-Z]+$
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/imageclass.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

#define OX 4
#define OY 4
#define MW 48
#define MH 32
#define DRAWINGS 5

static struct RastPort rp;               /* the one drawn into */
static struct BitMap *planes[2];
static UBYTE seen[2][MH][MW];           /* by ground: the drawings' bits */

static const char *which_names[] = {
    "DEPTH", "ZOOM", "SIZE", "CLOSE", NULL, "SDEPTH", NULL, NULL, NULL, NULL,
    "LEFT", "UP", "RIGHT", "DOWN", "CHECK", "MX"
};

static struct Image *draw(const struct DrawInfo *screens, WORD which, LONG size, ULONG state)
{
    static UWORD pens[NUMDRIPENS + 1];
    static struct Image box;
    struct DrawInfo dri = *screens;
    struct Image *im;
    WORD b, i, ground, x, y;

    memset(seen, 0, sizeof(seen));
    dri.dri_Pens = pens;
    for (b = 0; b < DRAWINGS; b++) {
        for (i = 0; i < 12; i++)
            pens[i] = b < 4 ? ((i + 1) >> b) & 1 : !((i + 1) & 1);
        pens[12] = (UWORD)~0;
        im = (struct Image *)NewObject(NULL, (STRPTR)"sysiclass", SYSIA_Which, which, SYSIA_Size, size,
                                       SYSIA_DrawInfo, (ULONG)&dri, TAG_END);
        if (!im)
            return NULL;
        box = *im;
        for (ground = 0; ground < 2; ground++) {
            SetRast(&rp, ground);
            DrawImageState(&rp, im, OX, OY, state, &dri);
            for (y = OY + box.TopEdge - 1; y <= OY + box.TopEdge + box.Height; y++)
                for (x = OX + box.LeftEdge - 1; x <= OX + box.LeftEdge + box.Width; x++)
                    seen[ground][y][x] |= ReadPixel(&rp, x, y) << b;
        }
        DisposeObject(im);
    }
    return &box;
}

static void show(const struct DrawInfo *dri, WORD which, WORD size, WORD state)
{
    static const struct { const char *name; ULONG state; } states[] = {
        { "normal", IDS_NORMAL }, { "selected", IDS_SELECTED },
        { "inactive", IDS_INACTIVENORMAL }, { "disabled", IDS_DISABLED }
    };
    static const struct { const char *name; LONG size; } sizes[] = {
        { "med", SYSISIZE_MEDRES }, { "low", SYSISIZE_LOWRES }, { "hi", SYSISIZE_HIRES }
    };
    struct Image *im;
    WORD x, y;

    im = draw(dri, which, sizes[size].size, states[state].state);
    probe_s(which_names[which]);
    probe_ch('/');
    probe_s(sizes[size].name);
    probe_ch(' ');
    probe_s(states[state].name);
    if (!im) {
        probe_s(" fail\n");
        return;
    }
    ps_box(im->LeftEdge, im->TopEdge, im->Width, im->Height);
    probe_ch('\n');
    for (y = OY + im->TopEdge - 1; y <= OY + im->TopEdge + im->Height; y++) {
        probe_s("   ");
        for (x = OX + im->LeftEdge - 1; x <= OX + im->LeftEdge + im->Width; x++) {
            UBYTE a = seen[0][y][x], b = seen[1][y][x], n = a & 15;

            if (a == 0 && b == (1 << DRAWINGS) - 1)
                probe_ch('-');
            else if (a != b || n < 1 || n > 12 || ((a >> 4) & 1) == (n & 1))
                probe_ch('?');
            else
                probe_ch('A' + n - 1);
        }
        probe_ch('\n');
    }
}

int main(void)
{
    static const UWORD defpens[] = { (UWORD)~0 };
    static const char *variants[] = {
        "== bitmap of 2 planes\n", "== DrawInfo of 2 planes\n", "== old look\n"
    };
    struct Screen *s;
    struct DrawInfo *dri;
    WORD which, size, state, i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    InitRastPort(&rp);
    planes[0] = rp.BitMap = AllocBitMap(MW, MH, 1, BMF_CLEAR, NULL);
    planes[1] = AllocBitMap(MW, MH, 2, BMF_CLEAR, NULL);
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000,
                       SA_ShowTitle, FALSE, SA_Quiet, TRUE, SA_Pens, (ULONG)defpens, TAG_END);
    dri = s ? GetScreenDrawInfo(s) : NULL;
    if (!planes[0] || !planes[1] || !dri)
        return 20;
    for (size = 0; size < 3; size++)
        for (which = DEPTHIMAGE; which <= MXIMAGE; which++)
            for (state = 0; which_names[which] && state < 4; state++)
                show(dri, which, size, state);
    for (i = 0; i < 3; i++) {
        struct DrawInfo other = *dri;

        rp.BitMap = planes[i == 0];
        if (i == 1)
            other.dri_Depth = 2;
        if (i == 2)
            other.dri_Flags &= ~DRIF_NEWLOOK;
        probe_s(variants[i]);
        for (which = DEPTHIMAGE; which <= MXIMAGE; which++)
            for (state = 0; which_names[which] && state < 2; state++)
                show(&other, which, 0, state);
    }
    FreeScreenDrawInfo(s, dri);
    CloseScreen(s);
    FreeBitMap(planes[0]);
    FreeBitMap(planes[1]);
    return 0;
}
