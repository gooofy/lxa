/*
 * Probe (Phase 282): the title that SetWindowTitles() gives the screen belongs
 * to the window: the screen shows it while that window is active.  AmiBlitz 3
 * says "program is running" this way while the program's own window is active.
 * rdd: original look (prints a hash of the title bar)
 * rdd: the look is in 0x[0-9a-f]{8}
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;

static struct Screen *scr;

/* the title bar: Title may be right and the bar still show another text */
static void bar(void)
{
    struct BitMap *bm = &scr->BitMap;
    ULONG h = 0;
    int p, y;

    for (p = 0; p < bm->Depth; p++)
        for (y = 0; y <= scr->BarHeight; y++)
            h = h * 31 + probe_hash(bm->Planes[p] + y * bm->BytesPerRow, scr->Width / 8);
    probe_s("  bar: ");
    probe_hex(h, 8);
    probe_ch('\n');
}
static struct Window *a, *b;

static void show(const char *what)
{
    Delay(10);
    probe_s(what);
    probe_s("\n  screen: ");
    probe_s((char *)scr->Title);
    probe_s(", first window: ");
    probe_s((char *)a->ScreenTitle);
    probe_s(", second window: ");
    probe_s((char *)b->ScreenTitle);
    probe_ch('\n');
    bar();
}

static struct Window *open_on(struct Screen *on, WORD y, const char *screentitle)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)on, WA_Left, 10, WA_Top, y, WA_Width, 200, WA_Height, 40,
                          WA_Title, (ULONG)"window", WA_Activate, TRUE,
                          screentitle ? WA_ScreenTitle : TAG_IGNORE, (ULONG)screentitle, TAG_END);
}

static struct Window *open(WORD y, const char *screentitle)
{
    return open_on(scr, y, screentitle);
}

static void only_screen(const char *what)
{
    Delay(10);
    probe_s(what);
    probe_s("\n  screen: ");
    probe_s((char *)scr->Title);
    probe_ch('\n');
    bar();
}

/* the active window is on another screen */
static void two_screens(void)
{
    struct Screen *other = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000,
                                          SA_Title, (ULONG)"other", SA_Behind, TRUE, TAG_END);
    struct Window *c;
    int with_b;

    if (!other)
        return;
    for (with_b = 0; with_b < 2; with_b++) {
        probe_s(with_b ? "-- another screen, two windows here\n" : "-- another screen, one window here\n");
        b = with_b ? open(80, "second") : NULL;
        a = open(20, "first");
        c = open_on(other, 20, "third");
        if (!a || !c || (with_b && !b))
            return;
        only_screen("the active window is on the other screen");
        SetWindowTitles(a, (UBYTE *)-1, (UBYTE *)"later");
        only_screen("the last active one here gets another screen title");
        if (b) {
            SetWindowTitles(b, (UBYTE *)-1, (UBYTE *)"second again");
            only_screen("the other one gets one");
        }
        CloseWindow(a);
        only_screen("the last active one here is closed");
        if (b) {
            SetWindowTitles(b, (UBYTE *)-1, (UBYTE *)"second once more");
            only_screen("the other one gets one");
            CloseWindow(b);
            only_screen("the other one is closed");
        }
        CloseWindow(c);
        only_screen("the window on the other screen is closed");
    }
    CloseScreen(other);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 2, SA_DisplayID, 0x8000,
                         SA_Title, (ULONG)"default", TAG_END);
    if (!scr)
        return 20;
    a = open(20, NULL);
    b = open(80, NULL);
    if (!a || !b)
        return 20;
    show("two windows, the second is active");
    SetWindowTitles(a, (UBYTE *)-1, (UBYTE *)"one");
    show("the first gets a screen title");
    SetWindowTitles(b, (UBYTE *)-1, (UBYTE *)"two");
    show("the second gets one");
    ActivateWindow(a);
    show("the first is active");
    SetWindowTitles(a, (UBYTE *)-1, (UBYTE *)"three");
    show("its screen title changes");
    SetWindowTitles(a, (UBYTE *)"new", (UBYTE *)-1);
    show("only its own title changes");
    SetWindowTitles(b, (UBYTE *)-1, NULL);
    show("the second gives its screen title back");
    ActivateWindow(b);
    show("the second is active");
    SetWindowTitles(b, (UBYTE *)-1, (UBYTE *)"four");
    show("its screen title changes");
    SetWindowTitles(b, (UBYTE *)-1, NULL);
    show("an active window gives its screen title back");
    CloseWindow(b);
    b = open(80, "own");
    if (!b)
        return 20;
    show("the second opened again with a screen title");
    CloseWindow(b);
    b = a;
    show("the second is closed");
    CloseWindow(a);
    only_screen("no window is open");
    two_screens();
    CloseScreen(scr);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
