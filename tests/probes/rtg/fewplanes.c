/*
 * Probe: pens a screen of the graphics board does not have: on screens of one,
 * two and four planes each call draws with pens beyond the last one, and the
 * pixels are read back.
 *
 * rdd: profile rtg
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static const UBYTE pens[] = { 0, 1, 2, 3, 5, 14, 16, 255 };
#define NPENS ((WORD)sizeof(pens))

static void row(struct RastPort *rp, const char *name, WORD y)
{
    WORD i;

    probe_s(name);
    probe_ch(':');
    for (i = 0; i < NPENS; i++) {
        probe_ch(' ');
        probe_dec(ReadPixel(rp, 10 + 20 * i, y));
    }
    probe_ch('\n');
}

static void planes(const char *name, UWORD depth)
{
    static const UWORD defpens[] = { (UWORD)~0 };
    static UBYTE chunky[16];
    struct Screen *s;
    struct RastPort *rp, temp;
    struct BitMap *bm;
    WORD i;

    P_SECTION(name);
    s = OpenScreenTags(NULL, SA_DisplayID, 0x50041000, SA_Width, 800, SA_Height, 600, SA_Depth, depth,
                       SA_ShowTitle, FALSE, SA_Quiet, TRUE, SA_Pens, (ULONG)defpens, TAG_DONE);
    if (!s) {
        probe_s("no screen\n");
        return;
    }
    rp = &s->RastPort;
    probe_s("depth");
    ps_kv("bitmap", rp->BitMap->Depth);
    ps_kv("attribute", GetBitMapAttr(rp->BitMap, BMA_DEPTH));
    ps_kv("mask", rp->Mask);
    probe_ch('\n');

    SetRast(rp, 0);
    for (i = 0; i < NPENS; i++) {
        SetAPen(rp, pens[i]);
        RectFill(rp, 20 * i, 0, 20 * i + 15, 5);
        Move(rp, 20 * i, 10);
        Draw(rp, 20 * i + 15, 10);
        WritePixel(rp, 10 + 20 * i, 15);
        SetBPen(rp, pens[i]);
        SetAPen(rp, 0);
        SetDrMd(rp, JAM2);
        Move(rp, 20 * i, 26);
        Text(rp, (STRPTR)"  ", 2);
        SetDrMd(rp, COMPLEMENT);
        SetAPen(rp, pens[i]);
        RectFill(rp, 20 * i, 30, 20 * i + 15, 35);
        SetDrMd(rp, JAM1);
    }
    row(rp, "RectFill", 2);
    row(rp, "Draw", 10);
    row(rp, "WritePixel", 15);
    row(rp, "Text, background", 24);
    row(rp, "complement", 32);
    for (i = 0; i < NPENS; i++)
        EraseRect(rp, 20 * i, 0, 20 * i + 15, 5);
    row(rp, "EraseRect", 2);
    for (i = 0; i < NPENS; i++) {
        memset(chunky, pens[i], sizeof(chunky));
        WriteChunkyPixels(rp, 20 * i, 40, 20 * i + 15, 40, chunky, 16);
    }
    row(rp, "WriteChunkyPixels", 40);
    bm = AllocBitMap(320, 8, 8, BMF_CLEAR, NULL);
    if (bm) {
        InitRastPort(&temp);
        temp.BitMap = bm;
        for (i = 0; i < NPENS; i++) {
            SetAPen(&temp, pens[i]);
            RectFill(&temp, 20 * i, 0, 20 * i + 15, 7);
        }
        BltBitMapRastPort(bm, 0, 0, rp, 0, 50, 160, 8, 0xc0);
        row(rp, "BltBitMapRastPort, eight planes", 54);
        WaitBlit();
        FreeBitMap(bm);
    }
    bm = AllocBitMap(320, 8, depth, BMF_CLEAR, rp->BitMap);
    if (bm) {
        InitRastPort(&temp);
        temp.BitMap = bm;
        for (i = 0; i < NPENS; i++) {
            SetAPen(&temp, pens[i]);
            RectFill(&temp, 20 * i, 0, 20 * i + 15, 7);
        }
        row(&temp, "RectFill, a friend's bitmap", 4);
        FreeBitMap(bm);
    }
    /* what is above the planes in a pixel before the call */
    memset(chunky, 255, sizeof(chunky));
    for (i = 0; i < 5; i++)
        WriteChunkyPixels(rp, 0, 60 + i, 15, 60 + i, chunky, 16);
    SetAPen(rp, 0);
    RectFill(rp, 0, 60, 15, 60);
    EraseRect(rp, 0, 61, 15, 61);
    SetDrMd(rp, COMPLEMENT);
    RectFill(rp, 0, 62, 15, 62);
    SetDrMd(rp, JAM1);
    Move(rp, 0, 63);
    Draw(rp, 15, 63);
    BltBitMapRastPort(rp->BitMap, 0, 70, rp, 0, 64, 16, 1, 0xc0);
    probe_s("pixels of 255 after RectFill, EraseRect, complement, Draw, a copy of 0:");
    for (i = 0; i < 5; i++) {
        probe_ch(' ');
        probe_dec(ReadPixel(rp, 10, 60 + i));
    }
    probe_ch('\n');
    WriteChunkyPixels(rp, 0, 80, 15, 80, chunky, 16);
    BltBitMapRastPort(rp->BitMap, 0, 80, rp, 0, 81, 16, 1, 0xc0);
    ClipBlit(rp, 0, 80, rp, 0, 82, 16, 1, 0xc0);
    probe_s("copies of 255 on the board:");
    for (i = 1; i < 3; i++) {
        probe_ch(' ');
        probe_dec(ReadPixel(rp, 10, 80 + i));
    }
    probe_ch('\n');
    WriteChunkyPixels(rp, 0, 100, 15, 100, chunky, 16);
    SetRast(rp, 0);
    row(rp, "SetRast 0 over 255", 100);
    SetRast(rp, 255);
    row(rp, "SetRast 255", 100);
    SetRast(rp, 2);
    row(rp, "SetRast 2", 100);
    CloseScreen(s);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    planes("one plane", 1);
    planes("two planes", 2);
    planes("four planes", 4);
    planes("eight planes", 8);
    return 0;
}
