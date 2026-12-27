/*
 * Probe: the menu check mark and Amiga key of a DrawInfo, by the screen's
 * font, resolution and pens.  Final Writer lays its menus out by their sizes.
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

    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
