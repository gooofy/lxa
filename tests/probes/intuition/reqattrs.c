/*
 * Probe: with what a requester's body is drawn (background, border, text and
 * image) when the program left other attributes in its window's RastPort.  Each
 * line: the pixels that differ from the same requester with a RastPort as it
 * was ("="; the first one on the topaz 9 screen: from that on the topaz 8 screen), then the requester layer's RastPort after Request(): font height,
 * pens, mode, mask, flags, style and spacing.
 * rdd: original look (counts the pixels of a text)
 * rdd: the look is in (?<=against the topaz 8 screen: )[1-9]\d*
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

#define W 200
#define H 80
#define ROW ((W + 15) / 16 * 2)

static struct Screen *g_s;
static struct Window *g_w;
static struct TextFont *g_font;
static UBYTE g_want[2][H][ROW], g_have[2][H][ROW];
static UWORD g_pattern[] = {0x1111, 0x2222, 0x4444, 0x8888};
static UWORD __chip g_bits[] = {0xff00, 0x8100, 0xbd00, 0xbd00, 0x8100, 0xff00};
static struct Image g_image = {80, 6, 8, 6, 1, g_bits, 1, 0, NULL};
static WORD g_xy[] = {0, 0, 117, 0, 117, 47, 0, 47, 0, 0};
static struct Border g_border = {1, 1, 1, 0, JAM1, 5, g_xy, NULL};
static struct TextAttr g_topaz8 = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
static struct TextAttr g_topaz9 = {(STRPTR)"topaz.font", 9, 0, FPF_ROMFONT};
static struct IntuiText g_text2 = {1, 0, JAM1, 6, 28, &g_topaz8, (UBYTE *)"Font", NULL};
static struct IntuiText g_text = {1, 0, JAM1, 6, 6, NULL, (UBYTE *)"Text", &g_text2};
static struct Requester g_r;

static void grab(UBYTE to[2][H][ROW])
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    WORD y, p;

    Delay(1);
    WaitBlit();
    for (p = 0; p < 2; p++)
        for (y = 0; y < H; y++)
            memcpy(to[p][y], bm->Planes[p] + (LONG)(y + g_w->TopEdge) * bm->BytesPerRow, ROW);
}

static void request(const char *what, UWORD flags, BOOL first)
{
    struct RastPort own;
    LONG x, y, n = 0;

    InitRastPort(&own);
    own.Layer = g_w->RPort->Layer;
    own.BitMap = g_w->RPort->BitMap;
    SetRast(&own, 3);
    memset(&g_r, 0, sizeof(g_r));
    g_r.LeftEdge = 20;
    g_r.TopEdge = 10;
    g_r.Width = 120;
    g_r.Height = 50;
    g_r.BackFill = 2;
    g_r.Flags = flags | USEREQIMAGE;
    g_r.ReqBorder = &g_border;
    g_r.ReqText = &g_text;
    g_r.ReqImage = &g_image;
    if (!Request(&g_r, g_w))
        return;
    grab(first ? g_want : g_have);
    probe_s("  "); probe_s(what); probe_s(": ");
    if (first)
        probe_s("drawn");
    else
    {
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++)
                if (((g_want[0][y][x >> 3] ^ g_have[0][y][x >> 3]) | (g_want[1][y][x >> 3] ^ g_have[1][y][x >> 3])) &
                    (0x80 >> (x & 7)))
                    n++;
        if (n)
            probe_dec(n);
        else
            probe_ch('=');
    }
    if (g_r.ReqLayer && g_r.ReqLayer != g_w->WLayer)
    {
        struct RastPort *rp = g_r.ReqLayer->rp;

        probe_s(", font "); probe_dec(rp->TxHeight);
        probe_s(" pens "); probe_dec(rp->FgPen); probe_ch(' '); probe_dec(rp->BgPen); probe_ch(' '); probe_dec(rp->AOlPen);
        probe_s(" mode "); probe_dec(rp->DrawMode);
        probe_s(" mask "); probe_hex(rp->Mask, 2);
        probe_s(" flags "); probe_hex(rp->Flags, 4);
        probe_s(" pattern "); probe_dec(rp->AreaPtrn != NULL);
        probe_s(" style "); probe_dec(rp->AlgoStyle);
        probe_s(" spacing "); probe_dec(rp->TxSpacing);
    }
    probe_ch('\n');
    EndRequest(&g_r, g_w);
}

static void run(struct TextAttr *font, UWORD flags)
{
    struct RastPort clean;

    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", SA_Font, font, TAG_END);
    if (!g_s)
        return;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 20, WA_Width, W, WA_Height, H,
                         WA_Borderless, TRUE, WA_Activate, TRUE, TAG_END);
    if (g_w)
    {
        probe_s("screen font "); probe_dec(font->ta_YSize); probe_s(flags ? ", no background\n" : "\n");
        clean = *g_w->RPort;
        if (font == &g_topaz9)
            request("against the topaz 8 screen", flags, FALSE);
        request("as it is", flags, TRUE);
        SetDrMd(g_w->RPort, COMPLEMENT);
        request("COMPLEMENT", flags, FALSE);
        *g_w->RPort = clean;
        SetAfPt(g_w->RPort, g_pattern, 2);
        request("area pattern", flags, FALSE);
        *g_w->RPort = clean;
        SetDrPt(g_w->RPort, 0x3333);
        request("line pattern", flags, FALSE);
        *g_w->RPort = clean;
        g_w->RPort->Mask = 1;
        request("mask 1", flags, FALSE);
        *g_w->RPort = clean;
        SetAPen(g_w->RPort, 2);
        SetBPen(g_w->RPort, 3);
        SetOPen(g_w->RPort, 1);
        request("pens and outline", flags, FALSE);
        *g_w->RPort = clean;
        SetFont(g_w->RPort, g_font);
        request("topaz 9", flags, FALSE);
        *g_w->RPort = clean;
        SetSoftStyle(g_w->RPort, FSF_BOLD | FSF_UNDERLINED, FSF_BOLD | FSF_UNDERLINED);
        request("bold and underlined", flags, FALSE);
        *g_w->RPort = clean;
        g_w->RPort->TxSpacing = 3;
        request("spacing", flags, FALSE);
        *g_w->RPort = clean;
        CloseWindow(g_w);
    }
    CloseScreen(g_s);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_font = OpenFont(&g_topaz9);
    if (!g_font)
        return 20;
    run(&g_topaz8, 0);
    run(&g_topaz9, 0);
    run(&g_topaz8, NOREQBACKFILL);
    CloseFont(g_font);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
