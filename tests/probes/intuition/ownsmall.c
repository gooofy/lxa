/*
 * Probe (Task S12b): NewScreen.CustomBitMap smaller than the screen, or without
 * planes: does the screen open, how large is it, and what of the bitmap is used?
 * rdd: original look (prints rows of text pixels)
 * rdd: the look is in (?<=^  x 8: ).*[1-9].*
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static void one(const char *name, WORD w, WORD h, WORD bw, WORD bh, WORD depth)
{
    struct BitMap bm;
    struct Screen *s;
    ULONG error = 0xffff, size = RASSIZE(640, 256) * 4;
    UBYTE *mem = AllocMem(size, MEMF_CHIP | MEMF_CLEAR);      /* more than any of them needs */
    struct TagItem t[] = {{SA_Width, 0}, {SA_Height, 0}, {SA_Depth, 2}, {SA_Title, (ULONG)"Small"},
                          {SA_BitMap, 0}, {SA_ErrorCode, 0}, {TAG_DONE, 0}};

    probe_s(name);
    if (!mem)
        return;
    InitBitMap(&bm, depth, bw, bh);
    if (depth)
        bm.Planes[0] = mem;
    if (depth > 1)
        bm.Planes[1] = mem + RASSIZE(640, 256);
    memset(mem + RASSIZE(bw, 1) * 30, 0xff, RASSIZE(bw, 1));    /* its line 30 */
    t[0].ti_Data = w;
    t[1].ti_Data = h;
    t[4].ti_Data = (ULONG)&bm;
    t[5].ti_Data = (ULONG)&error;
    s = OpenScreenTagList(NULL, t);
    if (s)
    {
        WORD y;

        probe_s(": ");
        probe_dec(s->Width);
        probe_ch('x');
        probe_dec(s->Height);
        probe_s(" bitmap ");
        probe_dec(s->BitMap.BytesPerRow);
        probe_ch('x');
        probe_dec(s->BitMap.Rows);
        probe_ch('x');
        probe_dec(s->BitMap.Depth);
        probe_s(depth && s->BitMap.Planes[0] == mem ? " ours" : " others");
        probe_s(" viewport ");
        probe_dec(s->ViewPort.DWidth);
        probe_ch('x');
        probe_dec(s->ViewPort.DHeight);
        probe_s(" layer ");
        probe_dec(s->BarLayer->bounds.MaxX);
        probe_ch(',');
        probe_dec(s->BarLayer->bounds.MaxY);
        probe_s("\n  x 8:");
        for (y = 0; y < 10; y++)     /* below: what of the bar goes beyond a narrow bitmap's line */
        {
            probe_ch(' ');
            probe_dec(ReadPixel(&s->RastPort, 8, y));
        }
        probe_s(" .. ");
        probe_dec(ReadPixel(&s->RastPort, 8, 30));
        CloseScreen(s);
    }
    else
    {
        probe_s(": no screen, error ");
        probe_dec(error);
    }
    probe_ch('\n');
    WaitBlit();
    FreeMem(mem, size);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    one("as large", 320, 100, 320, 100, 2);
    one("lower", 320, 100, 320, 50, 2);
    one("narrower", 320, 100, 160, 100, 2);
    one("both", 320, 100, 160, 50, 2);
    one("no planes", 320, 100, 320, 100, 0);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
