/*
 * Probe: which native screens are hidden (VP_HIDE, the private Screen.Flags
 * bit 0x2000, DHeight) when others cover them completely or in part, are
 * opened, closed, moved, brought to the front or sent to the back.  With screens of the graphics card:
 * rtg/nativescreen.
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

static struct Screen *g_first, *g_second;

/* the first position of the front screen, moved down line by line, at which the
 * one behind it is not hidden */
static void first_line(const char *label)
{
    struct Screen *s = IntuitionBase->FirstScreen;
    WORD i;

    for (i = 0; i < 12 && (s->NextScreen->ViewPort.Modes & VP_HIDE); i++)
        MoveScreen(s, 0, 1);
    P_LONG(label, s->TopEdge);
}

/* the screens from front to back: 1, 2, w(orkbench) */
static void show(const char *label)
{
    struct Screen *s;

    probe_s(label);
    probe_ch(':');
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen) {
        probe_ch(' ');
        probe_ch(s == g_first ? '1' : s == g_second ? '2' : 'w');
        probe_s(s->ViewPort.Modes & VP_HIDE ? " VP_HIDE" : " shown");
        if (s->Flags & 0x2000)
            probe_s(" 0x2000");
        if (s->ViewPort.DHeight != s->Height) {
            probe_s(" DHeight ");
            probe_dec(s->ViewPort.DHeight);
        }
        if (s->NextScreen)
            probe_ch(',');
    }
    probe_ch('\n');
}

static ULONG g_mode = 0x29000;

static struct Screen *open_part(LONG top, LONG height, BOOL behind)
{
    return OpenScreenTags(NULL, SA_DisplayID, g_mode, SA_Depth, 2, SA_Width, 640, SA_Top, top,
                          SA_Height, height, SA_Behind, behind, TAG_END);
}

/* where a screen is after a move, and what is shown then */
static void moved(struct Screen *s, const char *label)
{
    P_LONG(label, s->TopEdge);
    show("  so");
}

static struct Screen *open_screen(BOOL behind)
{
    return open_part(0, 256, behind);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    show("the Workbench");

    P_SECTION("one screen");
    g_first = open_screen(TRUE);
    show("1 opened behind");
    ScreenToBack(IntuitionBase->FirstScreen);
    show("Workbench to back");
    ScreenToBack(g_first);
    show("1 to back");
    ScreenToFront(g_first);
    show("1 to front");
    CloseScreen(g_first);
    g_first = NULL;
    show("1 closed");

    P_SECTION("two screens");
    g_first = open_screen(FALSE);
    show("1 opened");
    g_second = open_screen(TRUE);
    show("2 opened behind");
    ScreenToBack(g_first);
    show("1 to back");
    ScreenToBack(IntuitionBase->FirstScreen);
    show("Workbench to back");
    ScreenToFront(g_first);
    show("1 to front");
    CloseScreen(g_second);
    g_second = open_screen(TRUE);
    show("2 closed, opened behind");
    CloseScreen(g_first);
    g_first = NULL;
    show("1 closed");
    ScreenDepth(g_second, SDEPTH_TOFRONT, NULL);
    show("2 to front with ScreenDepth()");
    CloseScreen(g_second);
    g_second = NULL;
    show("2 closed");

    P_SECTION("partly covered");
    g_first = open_part(0, 100, FALSE);
    show("1 with 100 lines at the top");
    ScreenToBack(g_first);
    show("1 to back");
    ScreenToFront(g_first);
    g_second = open_part(100, 156, FALSE);
    show("2 from line 100 on");
    ScreenToFront(g_first);
    show("1 to front");
    MoveScreen(g_first, 0, 50);
    show("1 moved down by 50");
    MoveScreen(g_first, 0, -50);
    show("1 moved up again");
    CloseScreen(g_second);
    g_second = NULL;
    show("2 closed");
    CloseScreen(g_first);
    g_first = open_screen(FALSE);
    MoveScreen(g_first, 0, 1);
    show("1 with 256 lines, moved down by 1");
    MoveScreen(g_first, 0, 199);
    g_second = open_screen(TRUE);
    show("1 at 200, 2 opened behind");
    MoveScreen(g_first, 0, -200);
    show("1 at 0");
    ScreenToBack(IntuitionBase->FirstScreen);
    ScreenToBack(IntuitionBase->FirstScreen);
    show("1 and Workbench to back");
    CloseScreen(g_second);
    g_second = open_part(0, 255, FALSE);
    show("2 with 255 lines");
    CloseScreen(g_second);
    g_second = NULL;
    CloseScreen(g_first);
    g_first = NULL;
    show("both closed");

    P_SECTION("how many lines it takes");
    g_first = open_screen(FALSE);
    first_line("hires before the Workbench");
    CloseScreen(g_first);
    g_mode = 0x21000;
    g_first = open_screen(FALSE);
    first_line("lores before the Workbench");
    CloseScreen(g_first);
    g_mode = 0x29004;
    g_first = open_part(0, 512, FALSE);
    first_line("hires interlaced before the Workbench");
    show("then");
    g_mode = 0x29000;
    g_second = open_screen(FALSE);
    first_line("hires before interlaced");
    ScreenPosition(g_second, SPOS_ABSOLUTE, 0, 100, 0, 0);
    show("hires at 100");
    CloseScreen(g_second);
    CloseScreen(g_first);
    g_first = open_part(20, 236, FALSE);
    g_second = open_part(20, 236, FALSE);
    first_line("line 20 before line 20");
    CloseScreen(g_second);
    CloseScreen(g_first);
    g_first = g_second = NULL;
    show("all closed");

    P_SECTION("above the top");
    g_first = open_part(100, 256, FALSE);
    MoveScreen(g_first, 0, -101);
    moved(g_first, "1 from 100 by -101");
    MoveScreen(g_first, 0, -3);
    moved(g_first, "by -3");
    MoveScreen(g_first, 0, -100);
    moved(g_first, "by -100");
    ScreenPosition(g_first, SPOS_ABSOLUTE, 0, 100, 0, 0);
    MoveScreen(g_first, 0, -256);
    moved(g_first, "from 100 by -256");
    ScreenPosition(g_first, SPOS_ABSOLUTE, 0, -50, 0, 0);
    moved(g_first, "ScreenPosition to -50");
    MoveScreen(g_first, 0, -32000);
    moved(g_first, "by -32000");
    g_second = open_screen(TRUE);
    ScreenPosition(g_second, SPOS_ABSOLUTE, 0, -60, 0, 0);
    moved(g_second, "2 behind to -60");
    MoveScreen(g_first, 0, 32000);
    moved(g_first, "1 by 32000");
    MoveScreen(g_first, 0, 32000);
    moved(g_first, "1 by 32000 again");
    CloseScreen(g_second);
    CloseScreen(g_first);
    g_second = NULL;
    g_first = open_part(-20, 256, FALSE);
    moved(g_first, "opened at -20");
    MoveScreen(g_first, 0, 5);
    moved(g_first, "by 5");
    CloseScreen(g_first);
    g_first = open_part(-20, 256, FALSE);
    MoveScreen(g_first, 0, -5);
    moved(g_first, "opened at -20, by -5");
    CloseScreen(g_first);
    g_first = open_part(0, 100, FALSE);
    ScreenPosition(g_first, SPOS_ABSOLUTE, 0, 6999, 0, 0);
    MoveScreen(g_first, 0, 1);
    moved(g_first, "100 lines, at 6999 by 1");
    MoveScreen(g_first, 0, 1);
    moved(g_first, "by 1");
    ScreenPosition(g_first, SPOS_ABSOLUTE, 0, 20000, 0, 0);
    moved(g_first, "ScreenPosition to 20000");
    CloseScreen(g_first);
    g_first = open_part(0, 400, FALSE);
    MoveScreen(g_first, 0, -100);
    moved(g_first, "400 lines by -100");
    MoveScreen(g_first, 0, -300);
    moved(g_first, "by -300");
    CloseScreen(g_first);
    g_mode = 0x29004;
    g_first = open_part(0, 512, FALSE);
    MoveScreen(g_first, 0, -8);
    moved(g_first, "interlaced by -8");
    MoveScreen(g_first, 0, 20000);
    moved(g_first, "by 20000");
    ScreenPosition(g_first, SPOS_ABSOLUTE, 0, 200, 0, 0);
    MoveScreen(g_first, 0, -300);
    moved(g_first, "by -300");
    CloseScreen(g_first);
    g_first = NULL;
    show("closed");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
