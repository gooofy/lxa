/*
 * Probe (Task S24): Text() and BltTemplate() at every position, in every draw mode,
 * with any pens, masks, styles and lengths, in a window that another one covers in
 * part and at the edges of the window and of a bitmap.  Hashes of the planes, with
 * the other window there and after it has gone (its place in a smart refresh
 * window comes from the backing store).
 * rdd: original look (prints hashes of text)
 * rdd: the look is in 0x[0-9a-f]{8}
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include "gfxprobe.h"

#define W 200
#define H 40
#define TOP 20
#define LEFT 3

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static struct Screen *scr;
static struct TextFont *font[2];
static UBYTE *tmpl;                     /* 16 bytes a row */
static ULONG seed = 24;

static ULONG rnd(ULONG n)
{
    seed = seed * 1103515245UL + 12345;
    return (seed >> 16) % n;
}

/* the planes where the window is */
static ULONG hash(struct BitMap *bm, WORD top)
{
    ULONG h = 0;
    WORD p, y;

    for (p = 0; p < bm->Depth; p++)
        for (y = 0; y < H; y++)
            h = h * 33 + probe_hash(bm->Planes[p] + (ULONG)(top + y) * bm->BytesPerRow, 26);
    return h;
}

static void draw(struct RastPort *rp)
{
    static const UBYTE modes[] = { JAM1, JAM2, JAM2, COMPLEMENT, JAM1 | INVERSVID, JAM2 | INVERSVID,
                                   COMPLEMENT | INVERSVID };
    static const UBYTE masks[] = { 0xff, 0xff, 0xff, 1, 2, 6 };
    static UBYTE text[80];
    WORD i, n = (WORD)(rnd(4) ? 1 + rnd(12) : 1 + rnd(70));

    SetAPen(rp, rnd(8));
    SetBPen(rp, rnd(8));
    SetDrMd(rp, modes[rnd(sizeof(modes))]);
    rp->Mask = masks[rnd(sizeof(masks))];
    if (rnd(3)) {
        for (i = 0; i < n; i++)
            text[i] = (UBYTE)(rnd(9) ? 32 + rnd(95) : rnd(256));
        SetFont(rp, font[rnd(4) == 0]);
        SetSoftStyle(rp, rnd(3) ? 0 : rnd(8), FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
        Move(rp, (LONG)rnd(W + 30) - 30, (LONG)rnd(H + 8));
        Text(rp, text, n);
    } else {
        i = (WORD)rnd(17);
        BltTemplate((PLANEPTR)tmpl, i, 16, rp, (LONG)rnd(W), (LONG)rnd(H), 1 + rnd(100), 1 + rnd(12));
    }
}

static struct Window *window(WORD x, WORD y, WORD w, WORD h, ULONG refresh)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_Borderless, TRUE, WA_Activate, FALSE, refresh, TRUE, TAG_DONE);
}

static void windows(const char *name, ULONG refresh)
{
    struct Window *w, *over;
    struct RastPort *rp;
    WORD round, i;

    P_SECTION(name);
    for (round = 0; round < 24; round++) {
        w = window(LEFT, TOP, W, H, refresh);
        over = window((WORD)(LEFT + 20 + rnd(60)), (WORD)(TOP + 4 + rnd(12)), (WORD)(50 + rnd(60)),
                      (WORD)(8 + rnd(12)), WA_SmartRefresh);
        if (!w || !over)
            return;
        rp = w->RPort;
        SetRast(rp, rnd(8));
        for (i = 0; i < 5; i++)
            draw(rp);
        probe_dec(round);
        probe_ch(' ');
        probe_hex(hash(scr->RastPort.BitMap, TOP), 8);
        CloseWindow(over);
        probe_ch(' ');
        probe_hex(hash(scr->RastPort.BitMap, TOP), 8);
        probe_ch('\n');
        CloseWindow(w);
    }
}

/* no layer: only what is wholly inside, the rest is not clipped on 3.1 */
static void bitmap(void)
{
    static struct RastPort rp;
    static struct BitMap bm;
    WORD i, round, len, bold;

    P_SECTION("bitmap");
    InitBitMap(&bm, 3, 208, H);
    for (i = 0; i < 3; i++)
        if (!(bm.Planes[i] = AllocRaster(208, H)))
            return;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    for (round = 0; round < 24; round++) {
        SetRast(&rp, rnd(8));
        for (i = 0; i < 6; i++) {
            SetAPen(&rp, rnd(8));
            SetBPen(&rp, rnd(8));
            SetDrMd(&rp, rnd(8));
            rp.Mask = rnd(3) ? 0xff : rnd(8);
            bold = (WORD)rnd(2);
            SetFont(&rp, font[0]);
            SetSoftStyle(&rp, bold ? FSF_BOLD : 0, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
            len = (WORD)(1 + rnd(24));
            Move(&rp, rnd(208 - len * 8 - bold + 1), 6 + rnd(H - 8));
            Text(&rp, (STRPTR)"_The quick brown fox jumps" + rnd(3), len);
            BltTemplate((PLANEPTR)tmpl, rnd(17), 16, &rp, rnd(208 - 100), rnd(H - 12), 1 + rnd(100), 1 + rnd(12));
        }
        probe_dec(round);
        probe_ch(' ');
        probe_hex(hash(&bm, 0), 8);
        probe_ch('\n');
    }
    WaitBlit();
    for (i = 0; i < 3; i++)
        FreeRaster(bm.Planes[i], 208, H);
}

int main(void)
{
    static struct TextAttr topaz[2] = { { (STRPTR)"topaz.font", 8, 0, FPF_ROMFONT }, { (STRPTR)"topaz.font", 9, 0, FPF_ROMFONT } };
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    tmpl = gp_chip(NULL, 16 * 12);
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 3, SA_DisplayID, 0x8000, SA_Quiet, TRUE,
                         SA_ShowTitle, FALSE, TAG_DONE);
    if (!scr || !tmpl)
        return 20;
    for (i = 0; i < 16 * 12; i++)
        tmpl[i] = (UBYTE)rnd(256);
    for (i = 0; i < 2; i++)
        if (!(font[i] = OpenFont(&topaz[i])))
            return 20;
    windows("smart refresh", WA_SmartRefresh);
    windows("simple refresh", WA_SimpleRefresh);
    bitmap();
    CloseFont(font[0]);
    CloseFont(font[1]);
    CloseScreen(scr);
    FreeMem(tmpl, 16 * 12);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
