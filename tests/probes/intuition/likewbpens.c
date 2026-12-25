/*
 * Probe (Phase 281): a screen like the Workbench's has its pens and the new look
 * also without SA_Pens.  DrawInfo flags, pens, the screen's DetailPen and
 * BlockPen, depth.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static void show(const char *name, struct Screen *s)
{
    struct DrawInfo *d;
    WORD i;

    probe_s(name);
    probe_ch(':');
    if (!s) {
        probe_s(" no screen\n");
        return;
    }
    d = GetScreenDrawInfo(s);
    probe_s(d->dri_Flags & DRIF_NEWLOOK ? " new look, pens" : " old look, pens");
    for (i = 0; i < d->dri_NumPens; i++) {
        probe_ch(' ');
        probe_dec(d->dri_Pens[i]);
    }
    probe_s(", detail ");
    probe_dec(s->DetailPen);
    probe_s(", block ");
    probe_dec(s->BlockPen);
    probe_s(", depth ");
    probe_dec(d->dri_Depth);
    probe_ch('\n');
    FreeScreenDrawInfo(s, d);
}

#define SCREEN(name, ...) \
    s = OpenScreenTags(NULL, __VA_ARGS__, TAG_END); \
    show(name, s); \
    if (s) \
        CloseScreen(s)

int main(void)
{
    static UWORD none[] = {(UWORD)~0}, three[] = {1, 2, 3, (UWORD)~0};
    struct Screen *s;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase || !(s = LockPubScreen("Workbench")))
        return 20;
    show("Workbench", s);
    UnlockPubScreen(NULL, s);
    SCREEN("no tags about it", SA_Depth, 2);
    SCREEN("SA_Pens", SA_Depth, 2, SA_Pens, none);
    SCREEN("SA_Pens, one plane", SA_Depth, 1, SA_Pens, none);
    SCREEN("SA_LikeWorkbench", SA_LikeWorkbench, TRUE);
    SCREEN("SA_LikeWorkbench, three planes", SA_LikeWorkbench, TRUE, SA_Depth, 3);
    SCREEN("SA_LikeWorkbench, one plane", SA_LikeWorkbench, TRUE, SA_Depth, 1);
    SCREEN("SA_LikeWorkbench, SA_DetailPen, SA_BlockPen", SA_LikeWorkbench, TRUE, SA_DetailPen, 2, SA_BlockPen, 3);
    SCREEN("SA_LikeWorkbench, SA_Pens", SA_LikeWorkbench, TRUE, SA_Pens, none);
    SCREEN("SA_LikeWorkbench, SA_Pens with three", SA_LikeWorkbench, TRUE, SA_Pens, three);
    SCREEN("SA_Pens with three, SA_LikeWorkbench", SA_Pens, three, SA_LikeWorkbench, TRUE);
    SCREEN("SA_LikeWorkbench, SA_Pens NULL", SA_LikeWorkbench, TRUE, SA_Pens, NULL);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
