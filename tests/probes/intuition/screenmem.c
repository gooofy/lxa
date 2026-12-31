/*
 * Probe (Phase 294): what is missing after a screen and its windows are closed.
 * lxa kept a ClipRect for every layer there had been and the screen's TextAttr;
 * SaveLook, which must leave nothing behind, showed it.  And how often a screen
 * and a window open their font: a disk font that stays open is never freed.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "../diskfont/dfprobe.h"

struct Library *IntuitionBase;

static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };

static BOOL open_and_close(BOOL font, WORD windows)
{
    struct NewScreen ns = { 0, 0, 640, 64, 2, 0, 1, HIRES, CUSTOMSCREEN | SCREENBEHIND, NULL, NULL, NULL, NULL };
    struct NewWindow nw = { 0, 12, 200, 40, 0, 1, 0, WFLG_SMART_REFRESH | WFLG_DRAGBAR, NULL, NULL, (UBYTE *)"W",
                            NULL, NULL, 0, 0, 0, 0, CUSTOMSCREEN };
    struct Window *w[2];
    WORD i;

    ns.Font = font ? &topaz : NULL;
    nw.Screen = OpenScreen(&ns);
    if (!nw.Screen)
        return FALSE;
    for (i = 0; i < windows; i++, nw.LeftEdge += 50)
        w[i] = OpenWindow(&nw);
    while (--i >= 0)
        if (w[i])
            CloseWindow(w[i]);
    return CloseScreen(nw.Screen);
}

static void test(const char *name, BOOL font, WORD windows)
{
    ULONG before;
    BOOL ok = open_and_close(font, windows);    /* what is loaded or made once */

    before = AvailMem(MEMF_ANY);
    ok = ok && open_and_close(font, windows) && open_and_close(font, windows);
    probe_s(name);
    probe_s(ok ? ": missing " : ": failed, missing ");
    probe_dec(before - AvailMem(MEMF_ANY));
    probe_s("\n");
}

static void count(const char *what, const struct TextFont *tf, WORD before)
{
    probe_s(what);
    probe_dec(tf->tf_Accessors - before);
}

/* tf_Accessors while screens and a window with that font are open */
static void test_accessors(const char *name, struct TextFont *tf, struct TextAttr *ta)
{
    struct NewScreen ns = { 0, 0, 640, 64, 2, 0, 1, HIRES, CUSTOMSCREEN | SCREENBEHIND, ta, NULL, NULL, NULL };
    struct NewWindow nw = { 0, 20, 200, 40, 0, 1, 0, WFLG_SMART_REFRESH | WFLG_DRAGBAR, NULL, NULL, (UBYTE *)"W",
                            NULL, NULL, 0, 0, 0, 0, CUSTOMSCREEN };
    struct Screen *other;
    struct Window *w;
    WORD before = tf->tf_Accessors;

    probe_s(name);
    nw.Screen = OpenScreen(&ns);
    if (!nw.Screen)
        return;
    count(": screen ", tf, before);
    w = OpenWindow(&nw);
    count(", window ", tf, before);
    if (w)
        CloseWindow(w);
    count(", closed ", tf, before);
    other = OpenScreen(&ns);
    count(", two screens ", tf, before);
    if (other)
        CloseScreen(other);
    CloseScreen(nw.Screen);
    count(", all closed ", tf, before);
    probe_s("\n");
}

static void test_fonts(void)
{
    struct TextAttr disk = { (STRPTR)"lxprop.font", 11, 0, 0 };
    struct TextFont *tf;

    if (df_open_libs())
        return;
    test_accessors("default font", GfxBase->DefaultFont, NULL);
    if (df_setup() && (tf = OpenDiskFont(&disk))) {
        test_accessors("disk font", tf, &disk);
        CloseFont(tf);
    }
    df_cleanup();
    df_close_libs();
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    test("screen", FALSE, 0);
    test("screen with a font", TRUE, 0);
    test("screen with a window", TRUE, 1);
    test("screen with two windows", FALSE, 2);
    test_fonts();
    CloseLibrary(IntuitionBase);
    return 0;
}
