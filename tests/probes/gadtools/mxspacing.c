/*
 * Probe (Task V1): the distance between the buttons of MX_KIND: LAYOUTA_Spacing,
 * as programs of 2.0 give it (the editor AIDE of ACE BASIC), and GTMX_Spacing.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/graphics_protos.h>
#include <graphics/gfxbase.h>
#include <utility/tagitem.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct Library *IntuitionBase = NULL, *GadToolsBase = NULL;

static BOOL g_scaled = FALSE;

static void mx(const char *name, APTR vi, UWORD font, Tag tag1, LONG data1, Tag tag2, LONG data2)
{
    static STRPTR names[] = { (STRPTR)"One", (STRPTR)"Two", (STRPTR)"Three", NULL };
    static struct TextAttr topaz = { NULL, 8, 0, 0 };
    struct TagItem tags[5];
    struct NewGadget ng = { 20, 30, 17, 13, NULL, &topaz, 1, PLACETEXT_RIGHT, NULL, NULL };
    struct Gadget *list = NULL, *g;

    tags[0].ti_Tag = GTMX_Labels; tags[0].ti_Data = (ULONG)names;
    tags[1].ti_Tag = tag1; tags[1].ti_Data = data1;
    tags[2].ti_Tag = tag2; tags[2].ti_Data = data2;
    tags[3].ti_Tag = GTMX_Scaled; tags[3].ti_Data = g_scaled;
    tags[4].ti_Tag = TAG_END;
    ng.ng_VisualInfo = vi;
    topaz.ta_Name = (STRPTR)(font == 13 ? "v1tall.font" : "topaz.font");
    topaz.ta_YSize = font;
    probe_s(name);
    probe_ch(':');
    CreateGadgetA(MX_KIND, CreateContext(&list), &ng, tags);
    for (g = list; g; g = g->NextGadget)
    {
        probe_ch(' ');
        probe_dec(g->TopEdge);
        probe_ch('+');
        probe_dec(g->Height);
    }
    probe_ch('\n');
    FreeGadgets(list);
}

int main(void)
{
    /* topaz 8 with room below: for what the height of the font does */
    static struct TextAttr eight = { (STRPTR)"topaz.font", 8, 0, 0 };
    static struct TextFont tall;
    struct TextFont *font;
    struct Screen *scr;
    APTR vi;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!GfxBase || !IntuitionBase || !GadToolsBase)
        return 20;
    scr = LockPubScreen(NULL);
    vi = GetVisualInfoA(scr, NULL);
    mx("none", vi, 8, TAG_IGNORE, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 0", vi, 8, LAYOUTA_Spacing, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 3", vi, 8, LAYOUTA_Spacing, 3, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing -1", vi, 8, LAYOUTA_Spacing, -1, TAG_IGNORE, 0);
    mx("GTMX_Spacing 5", vi, 8, GTMX_Spacing, 5, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 3, GTMX_Spacing 5", vi, 8, LAYOUTA_Spacing, 3, GTMX_Spacing, 5);
    mx("GTMX_Spacing 5, LAYOUTA_Spacing 3", vi, 8, GTMX_Spacing, 5, LAYOUTA_Spacing, 3);
    mx("GTMX_Spacing 0, LAYOUTA_Spacing 3", vi, 8, GTMX_Spacing, 0, LAYOUTA_Spacing, 3);
    mx("GTMX_Spacing 5, LAYOUTA_Spacing 0", vi, 8, GTMX_Spacing, 5, LAYOUTA_Spacing, 0);
    mx("none, topaz 9", vi, 9, TAG_IGNORE, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 0, topaz 9", vi, 9, LAYOUTA_Spacing, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 3, topaz 9", vi, 9, LAYOUTA_Spacing, 3, TAG_IGNORE, 0);
    mx("GTMX_Spacing 5, topaz 9", vi, 9, GTMX_Spacing, 5, TAG_IGNORE, 0);
    font = OpenFont(&eight);
    tall = *font;
    tall.tf_Message.mn_Node.ln_Name = (char *)"v1tall.font";
    tall.tf_YSize = 13;
    tall.tf_Flags |= FPF_ROMFONT;
    tall.tf_Accessors = 0;
    tall.tf_Extension = NULL;
    AddFont(&tall);
    mx("none, 13 high", vi, 13, TAG_IGNORE, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 0, 13 high", vi, 13, LAYOUTA_Spacing, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 3, 13 high", vi, 13, LAYOUTA_Spacing, 3, TAG_IGNORE, 0);
    g_scaled = TRUE;
    mx("none, buttons 13 high", vi, 8, TAG_IGNORE, 0, TAG_IGNORE, 0);
    mx("LAYOUTA_Spacing 3, buttons 13 high", vi, 8, LAYOUTA_Spacing, 3, TAG_IGNORE, 0);
    mx("GTMX_Spacing 5, buttons 13 high", vi, 8, GTMX_Spacing, 5, TAG_IGNORE, 0);
    RemFont(&tall);
    CloseFont(font);
    FreeVisualInfo(vi);
    UnlockPubScreen(NULL, scr);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(GadToolsBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
