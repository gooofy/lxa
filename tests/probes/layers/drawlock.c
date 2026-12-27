/*
 * Probe: which drawing functions of one task wait while another task holds
 * the layer that they draw in (Directory Opus: what a program drew while
 * Intuition arranged the windows was lost).
 */
#include <dos/dostags.h>
#include <graphics/scale.h>
#include "layerprobe.h"

static struct gp_bm g, src;
static struct Layer_Info *li;
static volatile BOOL done;
static volatile int op;
static UWORD tpl[8] = { 0xffff, 0x8001, 0xffff, 0x8001, 0xffff, 0x8001, 0xffff, 0x8001 };
static UBYTE pens[64];

static const char *names[] = {
    "RectFill", "Draw", "Text", "WritePixel", "ReadPixel", "SetRast", "BltTemplate", "BltPattern",
    "BltBitMapRastPort", "BltMaskBitMapRastPort", "ClipBlit from the layer", "ClipBlit into the layer",
    "EraseRect", "ClearEOL", "ClearScreen", "PolyDraw", "DrawEllipse", "AreaEnd", "Flood",
    "WritePixelLine8", "ReadPixelLine8", "WritePixelArray8", "ReadPixelArray8", "WriteChunkyPixels",
    "ScrollRaster", "Move", "SetAPen", "TextLength", "LockLayerRom", "AttemptLockLayerRom",
};

static void worker(void)
{
    static WORD area[50];
    static struct AreaInfo ai;
    static struct TmpRas tr;
    static WORD points[] = { 5, 5, 9, 9 };
    struct Layer *l = lp_layers[0];
    struct RastPort rp = *l->rp, other, temp;
    PLANEPTR tmp = AllocRaster(160, 100);

    InitRastPort(&other);
    other.BitMap = &src.bm;
    InitRastPort(&temp);
    temp.BitMap = AllocBitMap(32, 1, 1, 0, NULL);
    InitArea(&ai, area, 10);
    rp.AreaInfo = &ai;
    InitTmpRas(&tr, tmp, RASSIZE(160, 100));
    rp.TmpRas = &tr;
    SetAPen(&rp, 1);
    Move(&rp, 3, 10);
    switch (op) {
        case 0: RectFill(&rp, 0, 0, 5, 5); break;
        case 1: Draw(&rp, 20, 20); break;
        case 2: Text(&rp, (STRPTR)"A", 1); break;
        case 3: WritePixel(&rp, 1, 1); break;
        case 4: ReadPixel(&rp, 1, 1); break;
        case 5: SetRast(&rp, 1); break;
        case 6: BltTemplate((PLANEPTR)tpl, 0, 2, &rp, 2, 2, 8, 8); break;
        case 7: BltPattern(&rp, NULL, 2, 2, 9, 9, 0); break;
        case 8: BltBitMapRastPort(&src.bm, 0, 0, &rp, 2, 2, 8, 8, 0xc0); break;
        case 9: BltMaskBitMapRastPort(&src.bm, 0, 0, &rp, 2, 2, 8, 8, 0xe0, src.bm.Planes[0]); break;
        case 10: ClipBlit(&rp, 0, 0, &other, 0, 0, 8, 8, 0xc0); break;
        case 11: ClipBlit(&other, 0, 0, &rp, 0, 0, 8, 8, 0xc0); break;
        case 12: EraseRect(&rp, 1, 1, 5, 5); break;
        case 13: ClearEOL(&rp); break;
        case 14: ClearScreen(&rp); break;
        case 15: PolyDraw(&rp, 2, points); break;
        case 16: DrawEllipse(&rp, 20, 20, 5, 5); break;
        case 17: AreaMove(&rp, 1, 1); AreaDraw(&rp, 9, 1); AreaDraw(&rp, 9, 9); AreaEnd(&rp); break;
        case 18: Flood(&rp, 1, 5, 5); break;
        case 19: WritePixelLine8(&rp, 1, 1, 16, pens, &temp); break;
        case 20: ReadPixelLine8(&rp, 1, 1, 16, pens, &temp); break;
        case 21: WritePixelArray8(&rp, 1, 1, 16, 1, pens, &temp); break;
        case 22: ReadPixelArray8(&rp, 1, 1, 16, 1, pens, &temp); break;
        case 23: WriteChunkyPixels(&rp, 1, 1, 16, 1, pens, 16); break;
        case 24: ScrollRaster(&rp, 1, 1, 0, 0, 9, 9); break;
        case 25: Move(&rp, 4, 4); break;
        case 26: SetAPen(&rp, 0); break;
        case 27: TextLength(&rp, (STRPTR)"A", 1); break;
        case 28: LockLayerRom(l); UnlockLayerRom(l); break;
        case 29: if (AttemptLockLayerRom(l)) UnlockLayerRom(l); break;
    }
    FreeBitMap(temp.BitMap);
    FreeRaster(tmp, 160, 100);
    Forbid();
    done = TRUE;
}

static BOOL wait_done(void)
{
    int i;

    for (i = 0; i < 50 && !done; i++)
        Delay(1);
    return done;
}

int main(void)
{
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!LayersBase || !gp_alloc(&g, 160, 100, 1) || !gp_alloc(&src, 64, 32, 1) || !(li = NewLayerInfo()))
        return 20;
    P_SECTION("another task holds the layer");
    for (op = 0; op < (int)(sizeof(names) / sizeof(names[0])); op++) {
        BOOL in_time;

        lp_layers[0] = CreateUpfrontLayer(li, &g.bm, 0, 0, 79, 79, LAYERSIMPLE, NULL);
        LockLayer(0, lp_layers[0]);
        done = FALSE;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, TAG_END);
        Delay(6);
        in_time = done;
        UnlockLayer(lp_layers[0]);
        probe_s(names[op]);
        probe_s(in_time ? ": at once\n" : wait_done() ? ": waits\n" : ": never returns\n");
        if (!done)
            return 20;
        Delay(1);
        DeleteLayer(0, lp_layers[0]);
    }
    DisposeLayerInfo(li);
    gp_free(&src);
    gp_free(&g);
    CloseLibrary(LayersBase);
    return 0;
}
