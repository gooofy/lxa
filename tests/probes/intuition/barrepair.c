/*
 * Probe (Phase 281): Intuition repairs the title bar of a screen when a window
 * that covered it goes away - closed, moved, sized or put behind another one -
 * and does it with its own picture of the bar: what the program drew there is
 * lost where the window was, and only there.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Screen *s;

/* one column every 16 pixels, rows 0..12; the title and the gadget apart */
static void bar(const char *label)
{
    WORD x, y;

    probe_s(label);
    probe_ch('\n');
    for (y = 0; y < 13; y++) {
        probe_s("  ");
        for (x = 200; x < 520; x += 8)
            probe_ch('0' + ReadPixel(&s->RastPort, x, y));
        probe_ch('\n');
    }
}

static struct Window *win(WORD x, WORD y, WORD wd, WORD h, ULONG flags)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, x, WA_Top, y,
                                      WA_Width, wd, WA_Height, h, WA_Borderless, TRUE,
                                      WA_Flags, flags | WFLG_BORDERLESS, WA_MinWidth, 10, WA_MinHeight, 4,
                                      WA_MaxWidth, 640, WA_MaxHeight, 200, TAG_END);
    if (!w)
        return NULL;
    SetRast(w->RPort, 3);
    return w;
}

static void run(ULONG flags, const char *name)
{
    struct Window *w, *v;

    P_SECTION(name);
    w = win(240, 0, 80, 40, flags);
    bar("covered");
    CloseWindow(w);
    Delay(5);
    bar("closed");
    w = win(240, 5, 80, 40, flags);
    MoveWindow(w, 96, 0);
    Delay(5);
    bar("moved right");
    MoveWindow(w, 0, 20);
    Delay(5);
    bar("moved down");
    CloseWindow(w);
    w = win(240, 3, 160, 40, flags);
    SizeWindow(w, -80, 0);
    Delay(5);
    bar("sized");
    CloseWindow(w);
    w = win(240, 0, 80, 40, flags);
    v = win(280, 4, 80, 40, flags);
    CloseWindow(w);
    Delay(5);
    bar("the lower of two closed");
    CloseWindow(v);
    Delay(5);
    bar("both closed");
    SetAPen(&s->RastPort, 3);
    RectFill(&s->RastPort, 220, 0, 500, 11);
    w = win(320, 0, 80, 40, flags);
    CloseWindow(w);
    Delay(5);
    bar("drawn over, then a window closed");
    ShowTitle(s, TRUE);
    Delay(5);
    bar("ShowTitle");
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    s = OpenScreenTags(NULL, SA_Depth, 2, SA_Width, 640, SA_Height, 200, SA_DisplayID, 0x8000,
                       SA_Title, (ULONG)"Bar", SA_SysFont, 0, TAG_END);
    if (!s)
        return 20;
    run(WFLG_SMART_REFRESH, "smart refresh");
    run(WFLG_SIMPLE_REFRESH, "simple refresh");
    CloseScreen(s);
    return 0;
}
