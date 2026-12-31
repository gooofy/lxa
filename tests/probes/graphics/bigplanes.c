/*
 * Probe: rows of a bitmap that lie more than 64 KB behind the start of
 * their plane.  An interleaved bitmap gets there early: 640 pixels in 16
 * colours from row 205 on, in 256 colours from row 103 on.
 *
 * Each call draws at row 250 of an interleaved 640x300 bitmap with eight
 * planes.  The probe looks at the memory itself and prints where the set
 * bits are, so that drawing and reading cannot be wrong together.
 * rdd: original look (prints numbers of text pixels)
 * rdd: the look is in ^Text: .*bits (?P<look>[1-9]\d*)
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <graphics/layers.h>
#include <graphics/rastport.h>
#include <graphics/scale.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/layers.h>
#include "probe.h"

#define W 640
#define H 300
#define D 8
#define Y 250

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase = NULL;
struct Library *LayersBase = NULL;

static struct BitMap *bm, *small;
static struct RastPort rp;
static UWORD *chip;

/* the set bits of the whole bitmap: rows, bytes and how many; then clear it */
static void show(const char *label)
{
    LONG top = -1, bottom = -1, left = W, right = -1, bits = 0, y, x, p;

    WaitBlit();
    for (y = 0; y < H; y++)
        for (p = 0; p < D; p++) {
            ULONG *row = (ULONG *)(bm->Planes[p] + (ULONG)y * bm->BytesPerRow);
            for (x = 0; x < W / 32; x++) {
                ULONG v = row[x];
                if (!v)
                    continue;
                row[x] = 0;
                if (top < 0)
                    top = y;
                bottom = y;
                if (x * 32 < left)
                    left = x * 32;
                if (x * 32 + 31 > right)
                    right = x * 32 + 31;
                for (; v; v &= v - 1)
                    bits++;
            }
        }
    probe_s(label);
    probe_s(": rows ");
    probe_dec(top);
    probe_s("-");
    probe_dec(bottom);
    probe_s(", columns ");
    probe_dec(left);
    probe_s("-");
    probe_dec(right);
    probe_s(", bits ");
    probe_dec(bits);
    probe_ch('\n');
}

static void drawing(void)
{
    static const struct TextAttr topaz = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
    struct TextFont *font = OpenFont(&topaz);
    WORD i;

    P_SECTION("drawing");
    if (font)
        SetFont(&rp, font);
    SetAPen(&rp, 255);
    SetDrMd(&rp, JAM1);

    WritePixel(&rp, 100, Y);
    show("WritePixel");
    RectFill(&rp, 33, Y, 98, Y + 3);
    show("RectFill");
    RectFill(&rp, 33, Y, 34, Y + 3);
    show("RectFill in one byte");
    SetDrMd(&rp, COMPLEMENT);
    RectFill(&rp, 33, Y, 98, Y + 3);
    show("RectFill COMPLEMENT");
    SetDrMd(&rp, JAM1);
    SetAfPt(&rp, chip, 1);
    RectFill(&rp, 33, Y, 98, Y + 3);
    SetAfPt(&rp, NULL, 0);
    show("RectFill with a pattern");
    Move(&rp, 40, Y);
    Draw(&rp, 90, Y);
    show("Draw across");
    Move(&rp, 40, Y - 5);
    Draw(&rp, 50, Y + 5);
    show("Draw aslant");
    Move(&rp, 40, Y);
    Text(&rp, (STRPTR)"lxa", 3);
    show("Text");
    BltTemplate((PLANEPTR)chip, 0, 2, &rp, 36, Y, 16, 4);
    show("BltTemplate");
    BltPattern(&rp, (PLANEPTR)chip, 36, Y, 51, Y + 3, 2);
    show("BltPattern");
    DrawEllipse(&rp, 100, Y, 20, 5);
    show("DrawEllipse");
    SetWriteMask(&rp, 0x10);
    RectFill(&rp, 33, Y, 98, Y + 3);
    SetWriteMask(&rp, 0xff);
    show("RectFill, one plane");
    BltBitMapRastPort(small, 0, 0, &rp, 36, Y, 32, 8, 0xc0);
    show("BltBitMapRastPort");
    BltBitMap(small, 0, 0, bm, 36, Y, 32, 8, 0xc0, 0xff, NULL);
    show("BltBitMap");
    BltMaskBitMapRastPort(small, 0, 0, &rp, 36, Y, 32, 8, 0xe0, small->Planes[0]);
    show("BltMaskBitMapRastPort");
    RectFill(&rp, 33, Y, 98, Y + 3);
    ScrollRaster(&rp, 0, 2, 0, Y - 10, 639, Y + 9);
    show("ScrollRaster");
    {
        struct BitScaleArgs a;
        for (i = 0; i < (WORD)sizeof(a); i++)
            ((UBYTE *)&a)[i] = 0;
        a.bsa_SrcWidth = 32;
        a.bsa_SrcHeight = 8;
        a.bsa_XSrcFactor = a.bsa_YSrcFactor = 1;
        a.bsa_XDestFactor = a.bsa_YDestFactor = 2;
        a.bsa_DestX = 64;
        a.bsa_DestY = Y;
        a.bsa_SrcBitMap = small;
        a.bsa_DestBitMap = bm;
        BitMapScale(&a);
        show("BitMapScale");
    }
    SetRast(&rp, 1);
    RectFill(&rp, 0, 0, 639, Y - 1);
    SetAPen(&rp, 0);
    RectFill(&rp, 0, 0, 639, Y - 1);
    SetAPen(&rp, 255);
    show("SetRast, all but the last 50 rows filled with pen 0");
    if (font)
        CloseFont(font);
}

static void reading(void)
{
    UBYTE *line = (UBYTE *)chip + 64;
    struct RastPort temp = rp;
    struct BitMap *tb = AllocBitMap(W, 1, D, 0, NULL);
    WORD i;

    P_SECTION("reading");
    /* set by hand: pen 0xa5 at 100,250 */
    for (i = 0; i < D; i++)
        if (0xa5 & (1 << i))
            bm->Planes[i][(ULONG)Y * bm->BytesPerRow + 12] |= 0x08;
    P_LONG("ReadPixel", ReadPixel(&rp, 100, Y));
    P_LONG("ReadPixel, the pixel beside it", ReadPixel(&rp, 101, Y));
    if (tb) {
        temp.Layer = NULL;
        temp.BitMap = tb;
        ReadPixelLine8(&rp, 96, Y, 16, line, &temp);
        P_BYTES("ReadPixelLine8", line, 8);
        ReadPixelArray8(&rp, 96, Y, 111, Y, line, &temp);
        P_BYTES("ReadPixelArray8", line, 8);
        for (i = 0; i < 16; i++)
            line[i] = 0xff;
        show("by hand");
        for (i = 0; i < 16; i++)
            line[i] = 0xff;
        WritePixelLine8(&rp, 96, Y, 16, line, &temp);
        show("WritePixelLine8");
        for (i = 0; i < 16; i++)
            line[i] = 0xff;
        WritePixelArray8(&rp, 96, Y, 111, Y, line, &temp);
        show("WritePixelArray8");
        WaitBlit();
        FreeBitMap(tb);
    }
}

/* a layer that another covers: its pixels are in a bitmap of their own */
static void covered(void)
{
    struct Layer_Info *li = NewLayerInfo();
    struct Layer *back, *front;

    P_SECTION("covered layer");
    if (!li)
        return;
    back = CreateUpfrontLayer(li, bm, 0, 0, W - 1, H - 1, LAYERSMART, NULL);
    if (back) {
        struct RastPort *r = back->rp;
        SetRast(r, 0);
        SetAPen(r, 0xa5);
        RectFill(r, 40, 200, 60, Y + 5);
        front = CreateUpfrontLayer(li, bm, 0, 0, W - 1, H - 1, LAYERSMART, NULL);
        if (front) {
            SetRast(front->rp, 0);
            P_LONG("ReadPixel", ReadPixel(r, 50, Y));
            P_LONG("ReadPixel above", ReadPixel(r, 50, 199));
            SetAPen(r, 0x3c);
            WritePixel(r, 100, Y);
            RectFill(r, 200, Y, 230, Y + 2);
            P_LONG("ReadPixel after WritePixel", ReadPixel(r, 100, Y));
            P_LONG("ReadPixel after RectFill", ReadPixel(r, 220, Y));
            show("what is seen");
            DeleteLayer(0, front);
        }
        show("uncovered");
        DeleteLayer(0, back);
        show("and deleted");
    }
    DisposeLayerInfo(li);
}

int main(void)
{
    WORD i, p;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    chip = AllocMem(256, MEMF_CHIP | MEMF_CLEAR);
    if (!GfxBase || !LayersBase || !chip)
        return 20;
    chip[0] = 0xf00f;
    chip[1] = 0x0ff0;
    chip[2] = 0xaaaa;
    chip[3] = 0x0001;
    bm = AllocBitMap(W, H, D, BMF_INTERLEAVED | BMF_CLEAR, NULL);
    small = AllocBitMap(32, 8, D, BMF_CLEAR, NULL);
    if (bm && small) {
        P_LONG("bytes from row to row", bm->BytesPerRow);
        for (p = 0; p < D; p++)
            for (i = 0; i < small->BytesPerRow * 8; i++)
                small->Planes[p][i] = 0xff;
        InitRastPort(&rp);
        rp.BitMap = bm;
        drawing();
        reading();
        covered();
    }
    WaitBlit();
    FreeBitMap(small);
    FreeBitMap(bm);
    FreeMem(chip, 256);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
