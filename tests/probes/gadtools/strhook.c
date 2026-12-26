/*
 * Probe (Phase 258): what GadTools' string and integer gadgets hand to
 * Intuition: the edit hook (GTST_EditHook, GTIN_EditHook), its work buffer,
 * the replace mode and the tab cycle flag; and where the cursor is after
 * GT_SetGadgetAttrs().
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/sghooks.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include "probe.h"

struct Library *IntuitionBase;
struct Library *GadToolsBase;

static struct Hook hook;

static void show(const char *name, struct Gadget *g)
{
    struct StringInfo *si;
    struct StringExtend *ext;

    P_SECTION(name);
    if (!g) {
        probe_s("no gadget\n");
        return;
    }
    si = (struct StringInfo *)g->SpecialInfo;
    ext = si->Extension;
    P_LONG("tab cycle", (g->Flags & GFLG_TABCYCLE) != 0);
    P_LONG("MaxChars", si->MaxChars);
    P_LONG("BufferPos", si->BufferPos);
    P_LONG("NumChars", si->NumChars);
    P_LONG("the hook", ext->EditHook == &hook);
    P_LONG("no hook", ext->EditHook == NULL);
    P_LONG("a work buffer", ext->WorkBuffer != NULL);
    P_HEX("InitialModes", ext->InitialModes);
}

int main(void)
{
    struct Screen *scr;
    struct Gadget *list = NULL, *g, *str;
    struct Window *w;
    static struct NewGadget ng = { 20, 20, 200, 14, (UBYTE *)"Label", NULL, 1, PLACETEXT_LEFT, NULL, NULL };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (!IntuitionBase || !GadToolsBase || !(scr = LockPubScreen(NULL)))
        return 20;
    ng.ng_TextAttr = scr->Font;
    ng.ng_VisualInfo = GetVisualInfo(scr, TAG_END);
    g = CreateContext(&list);
    str = g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)"text", TAG_END);
    show("string", g);
    g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)"text", GTST_EditHook, (ULONG)&hook, TAG_END);
    show("string with a hook", g);
    g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)"text", STRINGA_ReplaceMode, TRUE,
                     GA_TabCycle, FALSE, TAG_END);
    show("string in replace mode, no tab cycle", g);
    g = CreateGadget(INTEGER_KIND, g, &ng, GTIN_Number, 17, GTIN_EditHook, (ULONG)&hook, TAG_END);
    show("integer with a hook", g);
    w = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 80, WA_Gadgets, (ULONG)list, TAG_END);
    if (str && w) {
        struct StringInfo *si = (struct StringInfo *)str->SpecialInfo;

        si->BufferPos = 2;
        GT_SetGadgetAttrs(str, w, NULL, GTST_String, (ULONG)"longer text", TAG_END);
        show("set, cursor at 2", str);
        GT_SetGadgetAttrs(str, w, NULL, GTST_String, (ULONG)"a", TAG_END);
        show("set to a shorter text", str);
        CloseWindow(w);
    }
    FreeGadgets(list);
    FreeVisualInfo(ng.ng_VisualInfo);
    UnlockPubScreen(NULL, scr);
    return 0;
}
