/*
 * Probe (Phase 282): the title that SetWindowTitles() gives the screen belongs
 * to the window: the screen shows it while that window is active.  AmiBlitz 3
 * says "program is running" this way while the program's own window is active.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;

static struct Screen *scr;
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
}

static struct Window *open(WORD y, const char *screentitle)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 10, WA_Top, y, WA_Width, 200, WA_Height, 40,
                          WA_Title, (ULONG)"window", WA_Activate, TRUE,
                          screentitle ? WA_ScreenTitle : TAG_IGNORE, (ULONG)screentitle, TAG_END);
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
    Delay(10);
    probe_s("no window is open\n  screen: ");
    probe_s((char *)scr->Title);
    probe_ch('\n');
    CloseScreen(scr);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
