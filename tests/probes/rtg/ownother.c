/*
 * Probe (Task S12b): bitmaps that are of another kind than the screen: a planar
 * one on an RTG screen, one of the graphics board on a PAL screen.
 *
 * rdd: profile rtg
 */
#define LXA_P96_INLINES
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <lxa_p96.h>
#include "probe.h"

struct Library *P96Base = NULL;

static void one(const char *name, struct BitMap *bm, ULONG id, ULONG depth, WORD w, WORD h)
{
    ULONG error = 0xffff;
    struct Screen *s;

    probe_s(name);
    if (!bm)
    {
        probe_s(": no bitmap\n");
        return;
    }
    s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Depth, depth, SA_Width, w, SA_Height, h, SA_Quiet, TRUE,
                       SA_ShowTitle, FALSE, SA_BitMap, (ULONG)bm, SA_ErrorCode, (ULONG)&error, TAG_DONE);
    if (s)
    {
        struct RastPort rp;

        InitRastPort(&rp);
        rp.BitMap = bm;
        SetAPen(&s->RastPort, 1);
        RectFill(&s->RastPort, 20, 20, 29, 29);
        probe_s(": screen, RTG ");
        probe_dec(p96GetBitMapAttr(s->RastPort.BitMap, P96BMA_ISP96) != 0);
        probe_s(" depth ");
        probe_dec(GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH));
        probe_s(" drawn in ours ");
        probe_dec(ReadPixel(&rp, 25, 25));
        CloseScreen(s);
    }
    else
    {
        probe_s(": no screen, error ");
        probe_dec(error);
    }
    probe_ch('\n');
    WaitBlit();
    FreeBitMap(bm);
}

int main(void)
{
    P96Base = OpenLibrary(P96NAME, 2);
    if (!P96Base)
        return 0;
    one("board on board", p96AllocBitMap(640, 480, 8, BMF_CLEAR | BMF_DISPLAYABLE, NULL, RGBFB_CLUT),
        0x50031000, 8, 640, 480);
    one("board on PAL", p96AllocBitMap(640, 256, 8, BMF_CLEAR | BMF_DISPLAYABLE, NULL, RGBFB_CLUT), 0x29000, 2, 640, 256);
    one("planar on board", AllocBitMap(640, 480, 8, BMF_CLEAR | BMF_DISPLAYABLE, NULL), 0x50031000, 8, 640, 480);
    CloseLibrary(P96Base);
    return 0;
}
