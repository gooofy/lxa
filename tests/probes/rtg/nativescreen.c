/*
 * Probe: a screen of the Amiga's own chips among screens of the graphics
 * card (Picasso96 2.0, rtg profile): the order of the screens, the private
 * Screen.Flags bit 0x2000 and VP_HIDE.  ProTracker 4.1 opens such a pair.
 *
 * rdd: profile rtg
 */
#include <exec/types.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static struct Screen *g_native, *g_card;

/* the screens from front to back: n(ative), c(ard), w(orkbench) */
static void show(const char *label)
{
    struct Screen *s;

    probe_s(label);
    probe_ch(':');
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen) {
        probe_ch(' ');
        probe_ch(s == g_native ? 'n' : s == g_card ? 'c' : 'w');
        probe_s(s->Flags & 0x2000 ? " hidden" : " shown");
        if (s->ViewPort.Modes & VP_HIDE)
            probe_s(" VP_HIDE");
        if (!s->ViewPort.DHeight)
            probe_s(" DHeight 0");
        if (s->NextScreen)
            probe_ch(',');
    }
    probe_ch('\n');
}

static struct Screen *open_native(BOOL behind)
{
    return OpenScreenTags(NULL, SA_DisplayID, 0x29000, SA_Depth, 2, SA_Width, 640, SA_Height, 256,
                          SA_Behind, behind, TAG_END);
}

static struct Screen *open_card(BOOL behind)
{
    return OpenScreenTags(NULL, SA_DisplayID, 0x50031303, SA_Depth, 8, SA_Width, 640, SA_Height, 480,
                          SA_Behind, behind, TAG_END);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    show("the Workbench");

    P_SECTION("the native screen first");
    g_native = open_native(FALSE);
    show("native opened");
    g_card = open_card(FALSE);
    show("card opened");
    ScreenToFront(g_native);
    show("native to front");
    ScreenToBack(g_native);
    show("native to back");
    ScreenToFront(g_card);
    show("card to front");
    ScreenToBack(g_card);
    show("card to back");
    ScreenToFront(g_native);
    show("native to front");
    CloseScreen(g_native);
    g_native = NULL;
    show("native closed");

    P_SECTION("the native screen behind");
    g_native = open_native(TRUE);
    show("native opened behind");
    ScreenToFront(g_card);
    show("card to front");
    CloseScreen(g_card);
    g_card = NULL;
    show("card closed");
    ScreenToFront(g_native);
    show("native to front");
    g_card = open_card(TRUE);
    show("card opened behind");
    CloseScreen(g_native);
    g_native = NULL;
    show("native closed");
    CloseScreen(g_card);
    g_card = NULL;
    show("card closed");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
