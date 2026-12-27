/*
 * Probe: the colours of a screen as it opens, by its depth.
 */
#include <exec/types.h>
#include <graphics/view.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;

static void show(struct ColorMap *cm)
{
    WORD i;

    for (i = 0; i < 32; i++)
    {
        ULONG c[3];

        GetRGB32(cm, i, 1, c);
        probe_ch(i & 7 ? ' ' : '\n');
        probe_hex((c[0] >> 24 << 16) | (c[1] >> 24 << 8) | (c[2] >> 24), 6);
    }
    probe_ch('\n');
}

int main(void)
{
    struct Screen *s;
    LONG depth, full;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);

    for (full = 0; full < 2; full++)
        for (depth = 1; depth < 7; depth++)
        {
            s = OpenScreenTags(NULL, SA_Depth, depth, SA_FullPalette, full, TAG_END);
            probe_s(full ? "SA_FullPalette, depth " : "depth ");
            probe_dec(depth);
            show(s->ViewPort.ColorMap);
            CloseScreen(s);
        }
    s = LockPubScreen("Workbench");
    probe_s("Workbench");
    show(s->ViewPort.ColorMap);
    UnlockPubScreen(NULL, s);

    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
