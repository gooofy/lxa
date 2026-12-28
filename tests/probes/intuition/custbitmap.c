/*
 * Reference probe: screens that show a bitmap of the program's own
 * (NewScreen.CustomBitMap with CUSTOMBITMAP, SA_BitMap): what of it
 * OpenScreen() keeps, clears and draws in, bitmaps larger than the screen and
 * of another depth, and what CloseScreen() leaves.  Found with AmiBlitz 3's
 * example "NChunky Example", which draws straight into the bitplanes.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include <inline/graphics.h>

#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;


static struct NewScreen g_ns;

/* a bitmap with one line of 0xff in each plane at rows 5 and 30 */
static struct BitMap *bitmap(int w, int h, int depth, ULONG flags)
{
    struct BitMap *bm = AllocBitMap(w, h, depth, flags | BMF_CLEAR, NULL);
    struct RastPort rp;

    if (!bm)
        return NULL;
    InitRastPort(&rp);
    rp.BitMap = bm;
    SetAPen(&rp, 1);
    RectFill(&rp, 0, 5, w - 1, 5);
    RectFill(&rp, 0, 30, w - 1, 30);
    return bm;
}

static void pixels(const char *what, struct RastPort *rp, int x)
{
    int y;

    probe_s("  ");
    probe_s(what);
    probe_s(":");
    for (y = 0; y < 14; y++)
    {
        probe_ch(' ');
        probe_dec(ReadPixel(rp, x, y));
    }
    probe_s(" .. ");
    probe_dec(ReadPixel(rp, x, 30));
    probe_ch('\n');
}

static void look(struct Screen *s, struct BitMap *bm)
{
    struct RastPort rp;

    if (!s)
    {
        probe_s("  no screen\n");
        return;
    }
    probe_s("  screen ");
    probe_dec(s->Width);
    probe_ch('x');
    probe_dec(s->Height);
    probe_s(" flags ");
    probe_hex(s->Flags & ~0xf, 4);
    probe_s(" bitmap ");
    probe_dec(s->BitMap.BytesPerRow);
    probe_ch('x');
    probe_dec(s->BitMap.Rows);
    probe_ch('x');
    probe_dec(s->BitMap.Depth);
    probe_s(" flags ");
    probe_dec(s->BitMap.Flags);
    probe_s(" pad ");
    probe_hex(s->BitMap.pad, 4);
    probe_ch('\n');
    probe_s("  colours ");
    probe_dec(s->ViewPort.ColorMap->Count);
    probe_s(" viewport ");
    probe_dec(s->ViewPort.DWidth);
    probe_ch('x');
    probe_dec(s->ViewPort.DHeight);
    if (bm)
    {
        probe_s(" planes ");
        probe_s(s->BitMap.Planes[0] == bm->Planes[0] ? "ours" : "others");
        probe_s(" last ");
        probe_s(s->BitMap.Planes[bm->Depth - 1] == bm->Planes[bm->Depth - 1] ? "ours" : "others");
        probe_s(" rastport ");
        probe_s(s->RastPort.BitMap == bm ? "ours" : "not ours");
        probe_s(" rasinfo ");
        probe_s(s->ViewPort.RasInfo->BitMap == bm ? "ours" : "not ours");
    }
    probe_ch('\n');
    pixels("screen x 200", &s->RastPort, 200);
    if (bm)
    {
        InitRastPort(&rp);
        rp.BitMap = bm;
        pixels("ours x 200", &rp, 200);
        if (GetBitMapAttr(bm, BMA_WIDTH) > 320)
            pixels("ours x 340", &rp, 340);
    }
}

static void one(const char *name, struct BitMap *bm, int type, int show)
{
    struct Screen *s;
    struct RastPort rp;

    probe_s(name);
    probe_ch('\n');
    g_ns.CustomBitMap = show ? bm : NULL;
    g_ns.Type = CUSTOMSCREEN | type;
    s = OpenScreen(&g_ns);
    look(s, bm);
    if (s && bm && show)
    {
        /* what is drawn in one is in the other */
        InitRastPort(&rp);
        rp.BitMap = bm;
        SetAPen(&rp, 2);
        WritePixel(&rp, 100, 50);
        SetAPen(&s->RastPort, 1);
        WritePixel(&s->RastPort, 101, 50);
        probe_s("  drawn: screen ");
        probe_dec(ReadPixel(&s->RastPort, 100, 50));
        probe_s(", ours ");
        probe_dec(ReadPixel(&rp, 101, 50));
        probe_ch('\n');
    }
    if (s)
        CloseScreen(s);
    if (bm)
    {
        InitRastPort(&rp);
        rp.BitMap = bm;
        pixels("closed, ours x 200", &rp, 200);
        WaitBlit();
        FreeBitMap(bm);
    }
}

static void tags(const char *name, struct BitMap *bm, struct TagItem *t)
{
    struct Screen *s;

    probe_s(name);
    probe_ch('\n');
    s = OpenScreenTagList(NULL, t);
    look(s, bm);
    if (s)
        CloseScreen(s);
    WaitBlit();
    if (bm)
        FreeBitMap(bm);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_ns.Width = 320;
    g_ns.Height = 100;
    g_ns.Depth = 2;
    g_ns.DetailPen = 0;
    g_ns.BlockPen = 1;
    g_ns.DefaultTitle = "Own bitmap";

    one("no bitmap", NULL, 0, FALSE);
    one("no bitmap, SCREENQUIET", NULL, SCREENQUIET, FALSE);
    one("own bitmap", bitmap(320, 100, 2, BMF_DISPLAYABLE), CUSTOMBITMAP, TRUE);
    one("own bitmap, SCREENQUIET", bitmap(320, 100, 2, BMF_DISPLAYABLE), CUSTOMBITMAP | SCREENQUIET, TRUE);
    one("bitmap without CUSTOMBITMAP", bitmap(320, 100, 2, BMF_DISPLAYABLE), 0, TRUE);
    one("CUSTOMBITMAP without bitmap", NULL, CUSTOMBITMAP, FALSE);
    one("larger bitmap", bitmap(640, 200, 2, BMF_DISPLAYABLE), CUSTOMBITMAP, TRUE);
    one("deeper bitmap", bitmap(320, 100, 4, BMF_DISPLAYABLE), CUSTOMBITMAP, TRUE);
    g_ns.Depth = 3;
    one("flatter bitmap", bitmap(320, 100, 2, BMF_DISPLAYABLE), CUSTOMBITMAP, TRUE);
    g_ns.Depth = 2;
    one("interleaved bitmap", bitmap(320, 100, 2, BMF_DISPLAYABLE | BMF_INTERLEAVED), CUSTOMBITMAP, TRUE);

    {
        struct TagItem t[] = {
            { SA_Width, 320 }, { SA_Height, 100 }, { SA_Depth, 2 }, { SA_Title, (ULONG)"Own bitmap" },
            { SA_BitMap, 0 }, { TAG_DONE, 0 }
        };
        struct BitMap *bm = bitmap(320, 100, 2, BMF_DISPLAYABLE);

        t[4].ti_Data = (ULONG)bm;
        tags("SA_BitMap", bm, t);
        t[4].ti_Data = 0;
        tags("SA_BitMap NULL", NULL, t);
    }
    {
        static UWORD pens[] = { 0xffff };
        struct TagItem t[] = {
            { SA_Width, 320 }, { SA_Height, 100 }, { SA_Depth, 2 }, { SA_Title, (ULONG)"Quiet" },
            { SA_Quiet, TRUE }, { SA_Pens, (ULONG)pens }, { TAG_DONE, 0 }
        };

        tags("SA_Quiet, SA_Pens", NULL, t);
    }
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
