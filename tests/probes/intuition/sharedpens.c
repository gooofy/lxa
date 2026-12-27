/*
 * Probe: the pens in use on a screen as it opens, with SA_LikeWorkbench,
 * SA_SharePens and SA_FullPalette, and those of the Workbench.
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

static void show(const char *name, struct Screen *s)
{
    struct PaletteExtra *pe;
    WORD i, n;

    probe_s(name);
    if (!s)
    {
        probe_s(": none\n");
        return;
    }
    pe = s->ViewPort.ColorMap->PalExtra;
    n = 1 << s->BitMap.Depth;
    probe_s(": free ");
    probe_dec(pe->pe_NFree);
    probe_s(", shared ");
    probe_dec(pe->pe_NShared);
    probe_s(s->Flags & PENSHARED ? ", PENSHARED, in use" : ", in use");
    for (i = 0; i < n; i++)
        if (((UWORD *)pe->pe_RefCnt)[i])
        {
            probe_ch(' ');
            probe_dec(i);
        }
    probe_ch('\n');
}

#ifndef DEPTH_FIRST
#define DEPTH_FIRST 2
#define DEPTH_LAST 5
#endif

#define SCREEN(name, ...) \
    s = OpenScreenTags(NULL, SA_Depth, depth, __VA_ARGS__, TAG_END); \
    show(name, s); \
    if (s) \
        CloseScreen(s)

int main(void)
{
    static UWORD pens[] = {(UWORD)~0};
    struct Screen *s;
    LONG depth;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);

    for (depth = DEPTH_FIRST; depth <= DEPTH_LAST; depth++)
    {
        probe_s("depth ");
        probe_dec(depth);
        probe_ch('\n');
        SCREEN("SA_LikeWorkbench", SA_LikeWorkbench, TRUE);
        SCREEN("SA_LikeWorkbench, no SA_SharePens", SA_LikeWorkbench, TRUE, SA_SharePens, FALSE);
        SCREEN("SA_LikeWorkbench, no SA_FullPalette", SA_LikeWorkbench, TRUE, SA_FullPalette, FALSE);
        SCREEN("SA_LikeWorkbench, SA_Pens", SA_LikeWorkbench, TRUE, SA_Pens, pens);
        SCREEN("SA_SharePens", SA_SharePens, TRUE);
        SCREEN("SA_FullPalette", SA_FullPalette, TRUE);
        SCREEN("SA_FullPalette, SA_SharePens", SA_FullPalette, TRUE, SA_SharePens, TRUE);
        SCREEN("SA_FullPalette, SA_SharePens, SA_Pens", SA_FullPalette, TRUE, SA_SharePens, TRUE, SA_Pens, pens);
    }
    s = LockPubScreen("Workbench");
    show("Workbench", s);
    UnlockPubScreen(NULL, s);

    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
