/*
 * Probe: the menu check mark and Amiga key of a DrawInfo, by the screen's
 * font, resolution and pens.  Final Writer lays its menus out by their sizes.
 * And what DrawImage() makes of them on a screen with pens of its own when the
 * DrawInfo was freed and its memory has been used for something else.
 * rdd: original look (prints the images, pixel by pixel)
 * rdd: the look is in ^  [0-9a-f]+$
 */
#include <exec/types.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <intuition/imageclass.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;

#ifndef MODES
#define MODES 0x8000, 0x8004, 0, 0x8020
#endif

static void image(const char *name, struct Image *im)
{
    ULONG v;

    probe_s(name);
    if (!im)
    {
        probe_s("none");
        return;
    }
    probe_dec(im->Width);
    probe_ch('x');
    probe_dec(im->Height);
    if (im->Depth == CUSTOMIMAGEDEPTH)
    {
        GetAttr(IA_Width, im, &v);
        probe_s(" class ");
        probe_dec(v);
    }
}

static void show(struct Screen *s)
{
    struct DrawInfo *d;

    if (!s)
    {
        probe_s("none\n");
        return;
    }
    d = GetScreenDrawInfo(s);
    probe_s("font ");
    probe_dec(d->dri_Font->tf_YSize);
    image(": check mark ", d->dri_CheckMark);
    image(", Amiga key ", d->dri_AmigaKey);
    probe_ch('\n');
    FreeScreenDrawInfo(s, d);
}

/* the pens of the image's pixels, a line for each row */
static void draw(struct Screen *s, const char *name, struct Image *im)
{
    static const char digit[] = "0123456789abcdef";
    struct RastPort *rp = &s->RastPort;
    WORD x, y;

    probe_s(name);
    probe_ch('\n');
    if (!im)
        return;
    SetRast(rp, 0);
    DrawImage(rp, im, 0, 0);
    for (y = 0; y < im->Height; y++)
    {
        probe_s("  ");
        for (x = 0; x < im->Width; x++)
            probe_ch(digit[ReadPixel(rp, x, y) & 15]);
        probe_ch('\n');
    }
}

#define BLOCKS 60

static void drawn(ULONG mode)
{
    static UWORD own[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, (UWORD)~0};
    static struct TextAttr topaz = {"topaz.font", 8, 0, 1};
    static UWORD *mem[BLOCKS];
    struct Screen *s = OpenScreenTags(NULL, SA_Depth, 4, SA_DisplayID, mode, SA_Font, &topaz,
                                      SA_Pens, own, SA_ShowTitle, FALSE, TAG_END);
    struct DrawInfo *d;
    struct Image *check, *key;
    WORD i, k;

    probe_s("drawn with pens 4 to 15, mode ");
    probe_hex(mode, 8);
    probe_ch('\n');
    if (!s)
        return;
    d = GetScreenDrawInfo(s);
    check = d->dri_CheckMark;
    key = d->dri_AmigaKey;
    FreeScreenDrawInfo(s, d);
    for (i = 0; i < BLOCKS; i++)
        if ((mem[i] = AllocMem(i & 1 ? 32 : 64, MEMF_PUBLIC)) != NULL)
            for (k = 0; k < (i & 1 ? 16 : 32); k++)
                mem[i][k] = 2;
    draw(s, "check mark", check);
    draw(s, "Amiga key", key);
    for (i = 0; i < BLOCKS; i++)
        if (mem[i])
            FreeMem(mem[i], i & 1 ? 32 : 64);
    CloseScreen(s);
}

int main(void)
{
    static const ULONG modes[] = {MODES};
    static UWORD pens[] = {(UWORD)~0};
    static struct TextAttr attr[] = {{"topaz.font", 8, 0, 1}, {"topaz.font", 9, 0, 1}};
    struct Screen *s;
    WORD m, f, p;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);

    for (m = 0; m < sizeof(modes) / sizeof(modes[0]); m++)
        for (p = 0; p < 2; p++)
            for (f = 0; f < 3; f++)
            {
                probe_s(p ? "SA_Pens, mode " : "mode ");
                probe_hex(modes[m], 8);
                probe_ch(' ');
                s = OpenScreenTags(NULL, SA_Depth, 2, SA_DisplayID, modes[m],
                                   f < 2 ? SA_Font : TAG_IGNORE, f < 2 ? &attr[f] : NULL,
                                   p ? SA_Pens : TAG_IGNORE, pens, TAG_END);
                show(s);
                if (s)
                    CloseScreen(s);
            }
    probe_s("Workbench ");
    s = LockPubScreen("Workbench");
    show(s);
    UnlockPubScreen(NULL, s);
    drawn(modes[0]);
    drawn(modes[1]);

    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
