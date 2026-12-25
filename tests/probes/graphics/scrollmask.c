/*
 * Probe (Phase 281): ScrollRaster() and ScrollRasterBF() and the write mask of
 * the RastPort.  Rows of pens 7 and 0 (8 colours) are scrolled with several
 * masks: in a RastPort without a layer, in a window, and in a window partly
 * behind another one, whose hidden part is looked at afterwards.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <graphics/gfxmacros.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include "idump.h"

struct Library *IntuitionBase;
struct GfxBase *GfxBase;

static void fill(struct RastPort *rp)
{
    LONG y;

    rp->Mask = 0xff;
    SetDrMd(rp, JAM2);
    for (y = 0; y < 8; y++) {
        SetAPen(rp, y & 1 ? 0 : 7);
        RectFill(rp, 0, y * 8, 63, y * 8 + 7);
    }
    SetAPen(rp, 3);
    SetBPen(rp, 5);
}

static void show(struct RastPort *rp, LONG x)
{
    LONG y;

    rp->Mask = 0xff;
    probe_ch(' ');
    for (y = 0; y < 8; y++)
        probe_ch('0' + ReadPixel(rp, x, y * 8 + 1));
}

static void run(const char *title, struct RastPort *rp, struct Window *front, struct Screen *scr)
{
    static const UBYTE masks[] = { 0xff, 1, 2, 5, 0 };
    LONG i, bf;

    P_SECTION(title);
    for (bf = 0; bf < 2; bf++)
        for (i = 0; i < 5; i++) {
            if (front)
                MoveWindow(front, 200, 0), Delay(5);
            fill(rp);
            if (front)
                MoveWindow(front, -200, 0), Delay(5);
            rp->Mask = masks[i];
            if (bf)
                ScrollRasterBF(rp, 0, 8, 0, 0, 63, 63);
            else
                ScrollRaster(rp, 0, 8, 0, 0, 63, 63);
            if (front)
                MoveWindow(front, 200, 0), Delay(5);
            probe_s(bf ? "  BF " : "  ");
            ps_kv("mask", masks[i]);
            probe_ch(':');
            show(rp, 4);
            show(rp, 60);

            fill(rp);
            rp->Mask = masks[i];
            if (bf)
                ScrollRasterBF(rp, -16, 0, 0, 0, 63, 63);
            else
                ScrollRaster(rp, -16, 0, 0, 0, 63, 63);
            probe_s(" right:");
            show(rp, 4);
            show(rp, 60);
            probe_ch('\n');
        }
}

int main(void)
{
    struct Screen *scr;
    struct Window *w, *front;
    struct RastPort rp;
    struct BitMap *bm;

    IntuitionBase = OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    bm = AllocBitMap(64, 64, 3, BMF_CLEAR, NULL);
    InitRastPort(&rp);
    rp.BitMap = bm;
    run("no layer", &rp, NULL, NULL);
    FreeBitMap(bm);

    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 3, SA_DisplayID, 0x8000,
                         SA_Quiet, TRUE, TAG_END);
    if (!scr)
        return 20;
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 20, WA_Width, 64,
                       WA_Height, 64, WA_Borderless, TRUE, TAG_END);
    front = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 232, WA_Top, 10, WA_Width, 100,
                           WA_Height, 100, WA_Borderless, TRUE, TAG_END);
    if (!w || !front)
        return 20;
    run("window", w->RPort, NULL, scr);
    run("window, right half hidden", w->RPort, front, scr);
    CloseWindow(front);
    CloseWindow(w);
    CloseScreen(scr);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
