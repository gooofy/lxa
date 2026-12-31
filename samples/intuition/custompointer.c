/*
 * CustomPointer: a window with a pointer of its own while the program is busy.
 *
 * An empty requester keeps input from the window for that time.
 *
 * (C) 2026 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>

struct Library *IntuitionBase;

/* a clock, 13 x 13: two words for each line, after two and before two that are 0 */
static UWORD __chip g_clock[] = {
    0, 0,
    0x0f80, 0x0f80,
    0x3060, 0x3fe0,
    0x4010, 0x7ff0,
    0x4210, 0x7df0,
    0x8208, 0xfdf8,
    0x8208, 0xfdf8,
    0x8388, 0xfc78,
    0x8008, 0xfff8,
    0x8008, 0xfff8,
    0x4010, 0x7ff0,
    0x4010, 0x7ff0,
    0x3060, 0x3fe0,
    0x0f80, 0x0f80,
    0, 0
};

int main(void)
{
    struct Requester empty;
    struct Window *win;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    win = OpenWindowTags(NULL, WA_Activate, TRUE, TAG_END);     /* only the active window's pointer shows */
    if (win)
    {
        Delay(50);
        InitRequester(&empty);
        if (Request(&empty, win))
        {
            SetPointer(win, g_clock, 13, 16, -6, -6);
            Delay(100);                 /* busy */
            ClearPointer(win);
            EndRequest(&empty, win);
        }
        Delay(100);
        CloseWindow(win);
    }
    CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
