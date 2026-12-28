/*
 * Probe (Task S12b): a true colour bitmap of the program's own on an RTG
 * screen: the colours of its pens before, on and after the screen, whose
 * colour map CloseScreen() frees.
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

static struct BitMap *bm;

/* what pens 0 to 3 draw in bitmap b */
static void pens(const char *label, struct BitMap *b)
{
    struct RastPort rp;
    WORD i;

    InitRastPort(&rp);
    rp.BitMap = b;
    probe_s(label);
    for (i = 0; i < 4; i++)
    {
        SetAPen(&rp, i);
        RectFill(&rp, 100 + 10 * i, 100, 109 + 10 * i, 109);
        probe_ch(' ');
        probe_hex(p96ReadPixel(&rp, 105 + 10 * i, 105) & 0xffffff, 6);
    }
    probe_ch('\n');
}

int main(void)
{
    struct Screen *s;
    struct RastPort rp;
    APTR junk;

    P96Base = OpenLibrary(P96NAME, 2);
    if (!P96Base)
        return 0;
    bm = p96AllocBitMap(640, 480, 16, BMF_CLEAR | BMF_DISPLAYABLE, NULL, RGBFB_R5G6B5PC);
    if (!bm)
        return 0;
    pens("before", bm);
    s = OpenScreenTags(NULL, SA_DisplayID, 0x50031100, SA_Depth, 16, SA_Width, 640, SA_Height, 480,
                       SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_BitMap, (ULONG)bm, TAG_DONE);
    probe_s(s ? "screen\n" : "no screen\n");
    if (s)
    {
        SetRGB32(&s->ViewPort, 1, 0xffffffff, 0, 0);
        SetRGB32(&s->ViewPort, 2, 0, 0xffffffff, 0);
        SetRGB32(&s->ViewPort, 3, 0, 0, 0xffffffff);
        pens("screen", s->RastPort.BitMap);
        pens("ours", bm);
        p96RectFill(&s->RastPort, 300, 300, 309, 309, 0x00102030);
        InitRastPort(&rp);
        rp.BitMap = bm;
        probe_s("drawn on the screen: ours ");
        probe_hex(p96ReadPixel(&rp, 305, 305), 6);
        probe_ch('\n');
        CloseScreen(s);
    }
    /* what was freed is used again */
    junk = AllocMem(400000, MEMF_PUBLIC);
    if (junk)
    {
        ULONG *p = junk;
        LONG i;

        for (i = 0; i < 100000; i++)
            p[i] = 0x5a5a5a5a;
    }
    pens("closed", bm);
    if (junk)
        FreeMem(junk, 400000);
    /* and with another screen open */
    s = OpenScreenTags(NULL, SA_DisplayID, 0x50031100, SA_Depth, 16, SA_Width, 640, SA_Height, 480, TAG_DONE);
    if (s)
    {
        SetRGB32(&s->ViewPort, 1, 0xffffffff, 0xffffffff, 0);
        pens("another screen", s->RastPort.BitMap);
        pens("ours", bm);
        CloseScreen(s);
    }
    pens("both closed", bm);
    WaitBlit();
    p96FreeBitMap(bm);
    CloseLibrary(P96Base);
    return 0;
}
