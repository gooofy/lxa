/*
 * Probe (Task S20): during a refresh (BeginRefresh(), EndRefresh()) of a window
 * with a clip region the program stays limited to the damage after Intuition has
 * drawn, and after it changed the region itself.  Taking the region out lifts the
 * limit (and on 3.1 nothing can be drawn after the refresh: not looked at here).
 * rdd: original look (prints numbers of text and gadget pixels)
 * rdd: the look is in ^  the event: .*outside (?P<look>[1-9]\d*)
 */
#include "clipprobe.h"

static void render(struct RastPort *rp, struct Gadget *g)
{
    see(" ", rp->Layer);
    paint(rp, g);
}

static BOOL other_method(struct Gadget *g, Msg m, ULONG *result)
{
    return FALSE;
}

static const char *g_names[] = {"RefreshGList", "SetWindowTitles", "RefreshWindowFrame", "InstallClipRegion, the same",
                                "InstallClipRegion, another", "InstallClipRegion, none"};
#define NONE 5
#define EVENTS 6

static void event(WORD i)
{
    struct Layer *l = g_w->RPort->Layer;

    switch (i)
    {
        case 0: RefreshGList(&g_bool, g_w, NULL, -1); break;
        case 1: SetWindowTitles(g_w, "Other", (UBYTE *)-1); break;
        case 2: RefreshWindowFrame(g_w); break;
        case 3: InstallClipRegion(l, NULL); InstallClipRegion(l, g_region); break;
        case 4: InstallClipRegion(l, g_region2); break;
        case NONE: InstallClipRegion(l, NULL); break;
    }
}

static void refresh(BOOL gzz, WORD i)
{
    head(gzz ? "GimmeZeroZero" : "plain", g_names[i]);
    open_window(FALSE, gzz);
    CloseWindow(cover());
    Delay(10);
    grab();
    BeginRefresh(g_w);
    g_seen[0] = 0;
    event(i);
    diff("the event");
    grab();
    fill(COMPLEMENT, 1);
    diff("then the program");
    EndRefresh(g_w, TRUE);
    if (i != NONE)
    {
        grab();
        fill(COMPLEMENT, 1);
        diff("after the refresh");
    }
    close_window();
}

int main(void)
{
    WORD i;

    if (!start())
        return 20;
    for (i = 0; i < 2 * EVENTS; i++)
        refresh(i >= EVENTS, i % EVENTS);
    stop();
    return 0;
}
