/*
 * Probe (Task V1): a screen like the Workbench (SA_LikeWorkbench) in another mode, as
 * GadToolsBox opens one: is it a hires screen, by its flags and its borders?
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL;

static void look(const char *name, Tag tag1, ULONG data1, Tag tag2, ULONG data2, Tag tag3, ULONG data3)
{
    struct Screen *s = OpenScreenTags(NULL, tag1, data1, tag2, data2, tag3, data3, TAG_END);
    struct DrawInfo *dri;

    probe_s(name);
    if (!s)
    {
        probe_s(": none\n");
        return;
    }
    dri = GetScreenDrawInfo(s);
    probe_s(": "); probe_dec(s->Width); probe_ch('x'); probe_dec(s->Height); probe_ch('x'); probe_dec(dri->dri_Depth);
    probe_s(" flags "); probe_hex(s->Flags, 4);
    probe_s(" modes "); probe_hex(s->ViewPort.Modes, 4);
    probe_s(" id "); probe_hex(GetVPModeID(&s->ViewPort), 8);
    probe_s(" bar "); probe_dec(s->BarHeight); probe_ch(','); probe_dec(s->BarHBorder);
    probe_s(" menu "); probe_dec(s->MenuHBorder); probe_ch(','); probe_dec(s->MenuVBorder);
    probe_s(" resolution "); probe_dec(dri->dri_Resolution.X); probe_ch(','); probe_dec(dri->dri_Resolution.Y);
    probe_ch('\n');
    FreeScreenDrawInfo(s, dri);
    CloseScreen(s);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    look("like the Workbench", SA_LikeWorkbench, TRUE, TAG_IGNORE, 0, TAG_IGNORE, 0);
    look("lores", SA_LikeWorkbench, TRUE, SA_DisplayID, PAL_MONITOR_ID | LORES_KEY, TAG_IGNORE, 0);
    look("lores first", SA_DisplayID, PAL_MONITOR_ID | LORES_KEY, SA_LikeWorkbench, TRUE, TAG_IGNORE, 0);
    look("lores, 640 wide", SA_LikeWorkbench, TRUE, SA_DisplayID, PAL_MONITOR_ID | LORES_KEY, SA_Width, 640);
    look("lores, laced", SA_LikeWorkbench, TRUE, SA_DisplayID, PAL_MONITOR_ID | LORESLACE_KEY, TAG_IGNORE, 0);
    look("hires, laced", SA_LikeWorkbench, TRUE, SA_DisplayID, PAL_MONITOR_ID | HIRESLACE_KEY, TAG_IGNORE, 0);
    look("super-hires", SA_LikeWorkbench, TRUE, SA_DisplayID, PAL_MONITOR_ID | SUPER_KEY, TAG_IGNORE, 0);
    look("not like it, lores, 640 wide", SA_DisplayID, PAL_MONITOR_ID | LORES_KEY, SA_Width, 640, TAG_IGNORE, 0);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
