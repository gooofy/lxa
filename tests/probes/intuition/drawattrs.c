/*
 * Probe: does Intuition draw frames and gadgets with the attributes a program
 * left in its window's RastPorts?  PageStream 2 leaves COMPLEMENT in one and an
 * area pattern in the other; GFA-BASIC's CLIP leaves a clip region in the layer
 * and then changes the title.  Before each event all of the window is filled
 * with pen 3; then the pixels of each part are compared with those after the
 * same event with a RastPort as it was: "=", or the number of pixels that
 * differ.  The last line compares gadgets on a screen in topaz 9 with those on a
 * screen in topaz 8.
 * rdd: original look (prints numbers of text and gadget pixels)
 * rdd: the look is in (?<= )[1-9]\d* [1-9]\d*(?= =)
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/regions.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *LayersBase = NULL;

#define W 220
#define H 90
#define INNER_X 4                       /* of a GimmeZeroZero window */
#define INNER_Y 11

enum { BOOLIMAGE, BOOLBORDER, STRING, PROP, OLDPROP, BORDERPROP, BORDERIMAGE, GADGETS };
static const char *g_names[GADGETS + 1] = {"image", "border and text", "string", "prop", "old prop", "border prop", "border image", "frame and the rest"};

static struct Screen *g_s;
static struct Window *g_w, *g_o;
static BOOL g_gzz;
static struct TextFont *g_font;
static struct Region *g_region;         /* is in the window's layer during the event */

static UWORD __chip g_bits[] = {0xff00, 0x8100, 0xbd00, 0xbd00, 0x8100, 0xff00};
static UWORD g_pattern[] = {0x1111, 0x2222, 0x4444, 0x8888};
static struct Image g_image = {2, 2, 8, 6, 1, g_bits, 1, 0, NULL}, g_knob[3];
static WORD g_xy[] = {0, 0, 39, 0, 39, 11, 0, 11, 0, 0};
static struct Border g_border = {0, 0, 1, 0, JAM1, 5, g_xy, NULL};
static struct IntuiText g_text = {1, 0, JAM1, 2, 2, NULL, (UBYTE *)"Txt", NULL};
static UBYTE g_buffer[10] = "abc", g_undo[10];
static struct StringInfo g_si;
static struct PropInfo g_pi[3];
static struct Gadget g_g[GADGETS];

#define ROW ((W + 15) / 16 * 2)
#define EVENTS 5
typedef UBYTE Picture[2][H][ROW];       /* planes of the window; it starts at column 0 */
static Picture g_want[EVENTS], g_have;
static UBYTE g_owner[H][W];             /* the gadget a pixel belongs to */

static void gadget(WORD i, WORD x, WORD y, WORD w, WORD h, UWORD flags, UWORD activation, UWORD type, APTR render, APTR special)
{
    struct Gadget *g = &g_g[i];

    memset(g, 0, sizeof(*g));
    g->LeftEdge = x;
    g->TopEdge = y;
    g->Width = w;
    g->Height = h;
    g->Flags = GFLG_GADGHCOMP | flags;
    g->Activation = activation;
    g->GadgetType = type | (g_gzz && (activation & (GACT_RIGHTBORDER | GACT_TOPBORDER)) ? GTYP_GZZGADGET : 0);
    g->GadgetRender = render;
    g->SpecialInfo = special;
    g->NextGadget = i + 1 < GADGETS ? g + 1 : NULL;
}

static void gadgets(void)
{
    WORD i;

    for (i = 0; i < 3; i++)
    {
        g_pi[i].Flags = AUTOKNOB | FREEVERT | (i == 1 ? 0 : PROPNEWLOOK);
        g_pi[i].HorizBody = MAXBODY;
        g_pi[i].VertBody = 0x5000;
        g_pi[i].VertPot = 0x4000;
    }
    memset(&g_si, 0, sizeof(g_si));
    g_si.Buffer = g_buffer;
    g_si.UndoBuffer = g_undo;
    g_si.MaxChars = sizeof(g_buffer);
    gadget(BOOLIMAGE, 10, 20, 14, 12, GFLG_GADGIMAGE, 0, GTYP_BOOLGADGET, &g_image, NULL);
    gadget(BOOLBORDER, 30, 20, 40, 12, 0, 0, GTYP_BOOLGADGET, &g_border, NULL);
    g_g[BOOLBORDER].GadgetText = &g_text;
    gadget(STRING, 80, 20, 40, 10, 0, 0, GTYP_STRGADGET, NULL, &g_si);
    gadget(PROP, 130, 16, 12, 40, GFLG_GADGIMAGE, 0, GTYP_PROPGADGET, &g_knob[0], &g_pi[0]);
    gadget(OLDPROP, 150, 16, 12, 40, GFLG_GADGIMAGE, 0, GTYP_PROPGADGET, &g_knob[1], &g_pi[1]);
    gadget(BORDERPROP, -14, 14, 12, 40, GFLG_GADGIMAGE | GFLG_RELRIGHT, GACT_RIGHTBORDER, GTYP_PROPGADGET, &g_knob[2], &g_pi[2]);
    gadget(BORDERIMAGE, 130, 1, 12, 9, GFLG_GADGIMAGE, GACT_TOPBORDER, GTYP_BOOLGADGET, &g_image, NULL);
}

static void box(WORD i, WORD *x, WORD *y)
{
    BOOL inner = g_gzz && !(g_g[i].GadgetType & GTYP_GZZGADGET);

    *x = g_g[i].LeftEdge + (inner ? INNER_X : 0) + (g_g[i].Flags & GFLG_RELRIGHT ? W - 1 : 0);
    *y = g_g[i].TopEdge + (inner ? INNER_Y : 0);
}

static void owners(void)
{
    WORD i, x, y, k;

    memset(g_owner, GADGETS, sizeof(g_owner));
    for (i = 0; i < GADGETS; i++)
    {
        box(i, &x, &y);
        for (k = 0; k < g_g[i].Height; k++)
            memset(&g_owner[y + k][x], i, g_g[i].Width);
    }
}

static void grab(Picture to)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    WORD y, p;

    Delay(2);
    WaitBlit();
    for (p = 0; p < 2; p++)
        for (y = 0; y < H; y++)
            memcpy(to[p][y], bm->Planes[p] + (LONG)(y + g_w->TopEdge) * bm->BytesPerRow, ROW);
}

static void fill_layer(struct Layer *layer, WORD w, WORD h)
{
    struct RastPort own;

    InitRastPort(&own);
    own.Layer = layer;
    own.BitMap = g_s->RastPort.BitMap;
    SetAPen(&own, 3);
    RectFill(&own, 0, 0, w - 1, h - 1);
}

static void fill(void)
{
    if (g_gzz)
        fill_layer(g_w->BorderRPort->Layer, W, H);
    fill_layer(g_w->RPort->Layer, g_gzz ? g_w->GZZWidth : W, g_gzz ? g_w->GZZHeight : H);
}

static void compare(const char *event, Picture want)
{
    LONG n[GADGETS + 1];
    WORD i, x, y;

    grab(g_have);
    memset(n, 0, sizeof(n));
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
        {
            UBYTE diff = (want[0][y][x >> 3] ^ g_have[0][y][x >> 3]) | (want[1][y][x >> 3] ^ g_have[1][y][x >> 3]);

            if (!diff)
                x |= 7;
            else if (diff & (0x80 >> (x & 7)))
                n[g_owner[y][x]]++;
        }
    probe_s("  "); probe_s(event); probe_ch(':');
    for (i = 0; i <= GADGETS; i++)
    {
        probe_ch(' ');
        if (n[i])
            probe_dec(n[i]);
        else
            probe_ch('=');
    }
    probe_ch('\n');
}

static void events(BOOL first)
{
    static const char *names[EVENTS] = {"RefreshWindowFrame", "RefreshGList", "SetWindowTitles", "deactivated", "activated"};
    WORD i;

    SetWindowTitles(g_w, "Title", (UBYTE *)-1);
    for (i = 0; i < EVENTS; i++)
    {
        struct Region *old = NULL;

        fill();
        if (g_region)
            old = InstallClipRegion(g_w->RPort->Layer, g_region);
        switch (i)
        {
            case 0: RefreshWindowFrame(g_w); break;
            case 1: RefreshGList(g_g, g_w, NULL, GADGETS); break;
            case 2: SetWindowTitles(g_w, "Other", (UBYTE *)-1); break;
            case 3: ActivateWindow(g_o); break;
            case 4: ActivateWindow(g_w); break;
        }
        if (first)
            grab(g_want[i]);
        else
            compare(names[i], g_want[i]);
        if (g_region)
        {
            if (InstallClipRegion(g_w->RPort->Layer, old) != g_region)
                probe_s("  another region\n");
        }
    }
}

static void attributes(struct RastPort *rp, const struct RastPort *clean, WORD what)
{
    *rp = *clean;
    switch (what)
    {
        case 0: SetDrMd(rp, COMPLEMENT); break;
        case 1: SetDrMd(rp, JAM1 | INVERSVID); break;
        case 2: SetAfPt(rp, g_pattern, 2); break;
        case 3: SetDrPt(rp, 0x3333); break;
        case 4: rp->Mask = 1; break;
        case 5: SetAPen(rp, 2); SetBPen(rp, 3); SetOPen(rp, 1); break;
        case 6: SetFont(rp, g_font); break;
        case 7: SetSoftStyle(rp, FSF_BOLD | FSF_UNDERLINED, FSF_BOLD | FSF_UNDERLINED); break;
        case 8: rp->TxSpacing = 3; break;
    }
}

static void run(BOOL gzz)
{
    static const char *names[] = {"COMPLEMENT", "INVERSVID", "area pattern", "line pattern", "mask 1", "pens and outline",
                                  "topaz 9", "bold and underlined", "spacing"};
    struct RastPort clean, border;
    WORD i;

    g_gzz = gzz;
    gadgets();
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, W, WA_Height, H,
                         WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_Title, "Title",
                         WA_Activate, TRUE, WA_GimmeZeroZero, gzz, WA_Gadgets, g_g, TAG_END);
    if (!g_w)
        return;
    probe_s(gzz ? "GimmeZeroZero window\n" : "plain window\n");
    owners();
    clean = *g_w->RPort;
    if (gzz)
        border = *g_w->BorderRPort;
    events(TRUE);
    for (i = 0; i < (WORD)(sizeof(names) / sizeof(names[0])); i++)
    {
        probe_s(names[i]); probe_ch('\n');
        attributes(g_w->RPort, &clean, i);
        if (gzz)
            attributes(g_w->BorderRPort, &border, i);
        events(FALSE);
    }
    *g_w->RPort = clean;
    if (gzz)
        *g_w->BorderRPort = border;
    if ((g_region = NewRegion()))
    {
        struct Rectangle in = {15, 24, 134, 47};    /* cuts through some of the gadgets */

        OrRectRegion(g_region, &in);
        probe_s("clip region\n");
        events(FALSE);
        DisposeRegion(g_region);
        g_region = NULL;
    }
    CloseWindow(g_w);
}

/* the gadgets on a screen with another font, in a window without a title bar */
static void screen_font(struct TextAttr *font, BOOL first)
{
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", SA_Font, font, TAG_END);
    if (!g_s)
        return;
    g_gzz = FALSE;
    gadgets();
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, W, WA_Height, H,
                         WA_Borderless, TRUE, WA_Activate, TRUE, WA_Gadgets, g_g, TAG_END);
    if (g_w)
    {
        owners();
        fill();
        RefreshGList(g_g, g_w, NULL, GADGETS);
        if (first)
            grab(g_want[0]);
        else
            compare("RefreshGList", g_want[0]);
        CloseWindow(g_w);
    }
    CloseScreen(g_s);
}

int main(void)
{
    WORD i;
    static struct TextAttr topaz8 = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
    static struct TextAttr topaz9 = {(STRPTR)"topaz.font", 9, 0, FPF_ROMFONT};

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    LayersBase = OpenLibrary("layers.library", 37);
    if (!IntuitionBase || !GfxBase || !LayersBase)
        return 20;
    g_font = OpenFont(&topaz9);
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", TAG_END);
    if (!g_s || !g_font)
        return 20;
    g_o = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 240, WA_Top, 150, WA_Width, 40, WA_Height, 30,
                         WA_Borderless, TRUE, WA_Activate, FALSE, TAG_END);
    if (!g_o)
        return 20;
    probe_s("parts:");
    for (i = 0; i <= GADGETS; i++)
    {
        probe_s(i ? ", " : " ");
        probe_s(g_names[i]);
    }
    probe_ch('\n');
    run(FALSE);
    run(TRUE);
    CloseWindow(g_o);
    CloseScreen(g_s);
    probe_s("a screen in topaz 9\n");
    screen_font(&topaz8, TRUE);
    screen_font(&topaz9, FALSE);
    CloseFont(g_font);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
