/*
 * Probe: the colours of a screen opened with SA_Colors and SA_Colors32: which
 * pens change, which of the two wins, where a table ends, colours the screen
 * does not have; with SA_Pens, SA_SharePens, SA_LikeWorkbench and
 * SA_FullPalette beside them.  Final Writer opens its screen with SA_Colors.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/view.h>
#include <graphics/displayinfo.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

#ifndef SCREEN_ID
#define SCREEN_ID (PAL_MONITOR_ID | HIRES_KEY)
#endif

static ULONG g_before[256 * 3], g_now[256 * 3];

/* the colours that are not those of a screen without the tags */
static void show(const char *name, struct Screen *s)
{
    struct ColorMap *cm;
    struct DrawInfo *d;
    LONG n, i;

    probe_s(name); probe_ch(':');
    if (!s)
    {
        probe_s(" no screen\n");
        return;
    }
    cm = s->ViewPort.ColorMap;
    n = cm->Count > 256 ? 256 : cm->Count;
    probe_ch(' '); probe_dec(cm->Count); probe_s(" colours");
    GetRGB32(cm, 0, n, g_now);
    for (i = 0; i < n; i++)
        if (memcmp(&g_now[i * 3], &g_before[i * 3], 12))
        {
            probe_s(", "); probe_dec(i); probe_ch(' ');
            probe_hex(g_now[i * 3], 8); probe_ch(' ');
            probe_hex(g_now[i * 3 + 1], 8); probe_ch(' ');
            probe_hex(g_now[i * 3 + 2], 8);
        }
    probe_s("; pens");
    d = GetScreenDrawInfo(s);
    for (i = 0; i < d->dri_NumPens; i++)
    {
        probe_ch(' ');
        probe_dec(d->dri_Pens[i]);
    }
    FreeScreenDrawInfo(s, d);
    probe_s("; best for yellow ");
    probe_dec(ObtainBestPen(cm, 0xffffffff, 0xffffffff, 0, OBP_Precision, PRECISION_GUI, TAG_END));
    probe_ch('\n');
}

static void plain(ULONG depth, ULONG tag)
{
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, SCREEN_ID, SA_Depth, depth, tag, TRUE, TAG_END);
    LONG n;

    if (!s)
        return;
    memset(g_before, 0, sizeof(g_before));
    n = s->ViewPort.ColorMap->Count;
    GetRGB32(s->ViewPort.ColorMap, 0, n > 256 ? 256 : n, g_before);
    probe_s("depth "); probe_dec(depth); probe_ch('\n');
    CloseScreen(s);
}

#define SCREEN(name, depth, ...) \
    s = OpenScreenTags(NULL, SA_DisplayID, SCREEN_ID, SA_Depth, depth, __VA_ARGS__, TAG_END); \
    show(name, s); \
    if (s) \
        CloseScreen(s)

int main(void)
{
    static struct ColorSpec four[] = {{0, 15, 15, 15}, {1, 0, 0, 0}, {2, 10, 11, 12}, {3, 1, 2, 3}, {-1, 0, 0, 0}};
    static struct ColorSpec sparse[] = {{3, 15, 0, 0}, {1, 0, 15, 0}, {3, 0, 0, 15}, {-1, 0, 0, 0}};
    static struct ColorSpec high[] = {{1, 0x1f, 0xf5, 0xff0}, {17, 1, 1, 1}, {-1, 0, 0, 0}};
    static struct ColorSpec none[] = {{-1, 0, 0, 0}};
    /* (a colour that the ColorMap does not have crashes 3.1, NULL too) */
    static struct ColorSpec outside[] = {{1, 1, 1, 1}, {9, 15, 15, 0}, {31, 2, 2, 2}, {2, 5, 5, 5}, {-1, 0, 0, 0}};
#ifdef SCREEN_DEPTH
    static struct ColorSpec beyond[] = {{1, 1, 1, 1}, {32, 3, 3, 3}, {255, 4, 4, 4}, {-1, 0, 0, 0}};
#endif
    static ULONG rgb[] = {(2UL << 16) | 1, 0x12345678, 0x9abcdef0, 0x11223344, 0xffffffff, 0x80000000, 0x00ffffff, 0};
    static ULONG runs[] = {(1UL << 16) | 0, 0xaaaaaaaa, 0xbbbbbbbb, 0xcccccccc, (1UL << 16) | 3, 0x01010101, 0x02020202,
                           0x03030303, 0};
    static UWORD pens[] = {(UWORD)~0}, mine[] = {0, 1, 1, 2, 1, 3, 1, 0, 3, (UWORD)~0};
    static struct TagItem ext[] = {{SA_Colors, (ULONG)four}, {TAG_END, 0}};
    static struct ExtNewScreen ns = {0, 0, 640, 200, 2, 0, 1, HIRES, CUSTOMSCREEN | NS_EXTENDED, NULL, NULL, NULL, NULL, ext};
    struct Screen *s;
    ULONG depth;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
#ifndef SCREEN_DEPTH
    plain(2, TAG_IGNORE);
    SCREEN("no colours", 2, TAG_IGNORE, 0);
    SCREEN("four", 2, SA_Colors, four);
    SCREEN("sparse, one twice", 2, SA_Colors, sparse);
    SCREEN("more than 4 bits", 2, SA_Colors, high);
    SCREEN("empty", 2, SA_Colors, none);
    SCREEN("outside", 2, SA_Colors, outside);
    SCREEN("two tables", 2, SA_Colors, four, SA_Colors, sparse);
    SCREEN("SA_Colors32", 2, SA_Colors32, rgb);
    SCREEN("SA_Colors32, runs", 2, SA_Colors32, runs);
    SCREEN("SA_Colors, then SA_Colors32", 2, SA_Colors, four, SA_Colors32, rgb);
    SCREEN("SA_Colors32, then SA_Colors", 2, SA_Colors32, rgb, SA_Colors, four);
    SCREEN("SA_Pens", 2, SA_Colors, four, SA_Pens, pens);
    SCREEN("SA_Pens of its own", 2, SA_Pens, mine, SA_Colors, four);
    SCREEN("SA_SharePens", 2, SA_Colors, four, SA_SharePens, TRUE);
    s = OpenScreen((struct NewScreen *)&ns);
    show("ExtNewScreen", s);
    if (s)
        CloseScreen(s);
    s = OpenScreenTags((struct NewScreen *)&ns, SA_Colors, sparse, TAG_END);
    show("ExtNewScreen and a tag", s);
    if (s)
        CloseScreen(s);
#endif
#ifdef SCREEN_DEPTH
    for (depth = SCREEN_DEPTH; depth <= SCREEN_DEPTH; depth++)
#else
    for (depth = 3; depth <= 6; depth++)
#endif
    {
        plain(depth, TAG_IGNORE);
        SCREEN("four", depth, SA_Colors, four);
        SCREEN("outside", depth, SA_Colors, outside);
#ifdef SCREEN_DEPTH
        SCREEN("beyond", depth, SA_Colors, beyond);
#endif
        SCREEN("SA_Colors, SA_Colors32 and SA_Pens", depth, SA_Colors, four, SA_Colors32, rgb, SA_Pens, pens);
        SCREEN("SA_SharePens and SA_Pens", depth, SA_Colors, four, SA_SharePens, TRUE, SA_Pens, pens);
    }
#ifndef SCREEN_DEPTH
    plain(3, SA_FullPalette);
    SCREEN("SA_FullPalette", 3, SA_FullPalette, TRUE, SA_Colors, four);
    plain(3, SA_LikeWorkbench);
    SCREEN("SA_LikeWorkbench", 3, SA_LikeWorkbench, TRUE, SA_Colors, four);
#endif
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
