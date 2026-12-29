/*
 * Probe: ZipWindow() while the user drags or sizes the window, and once more
 * after it: the place and size the drag gave the window are what it comes back
 * to.  With and without WA_Zoom, and WFLG_ZOOMED while the frame is shown.
 */
#include "menusess.h"

static void zip(void) { ZipWindow(g_a); }

static void box(const char *what)
{
    printf("  %s: %d,%d %dx%d, zoomed %d\n", what, g_a->LeftEdge, g_a->TopEdge, g_a->Width, g_a->Height,
           (g_a->Flags & WFLG_ZOOMED) != 0);
}

static void one(const char *what, BOOL zoom, BOOL size, BOOL before)
{
    static WORD alt[4] = { 10, 20, 120, 50 };
    WORD x, y;

    printf("%s, %s%s\n", what, zoom ? "WA_Zoom" : "no WA_Zoom", before ? ", zoomed before" : "");
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                         WA_MinWidth, 60, WA_MinHeight, 30, WA_MaxWidth, 400, WA_MaxHeight, 180, WA_Activate, TRUE,
                         WA_DragBar, TRUE, WA_SizeGadget, TRUE, zoom ? WA_Zoom : TAG_IGNORE, (ULONG)alt, TAG_END);
    Delay(5);
    if (before) {
        zip();
        Delay(5);
        box("zipped");
    }
    x = g_a->LeftEdge + (size ? g_a->Width - 4 : 30);
    y = g_a->TopEdge + (size ? g_a->Height - 3 : 3);
    move(x, y, 0);
    button(IECODE_LBUTTON);
    move(x + 30, y + 20, IEQUALIFIER_LEFTBUTTON);
    start(zip);
    Delay(6);
    box("called with the button held");
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("  ends %d", job_ends(50));
    printf(", input goes on %d\n", finish_events());
    Delay(5);
    box("released");
    zip();
    Delay(5);
    box("zipped");
    zip();
    Delay(5);
    box("zipped");
    CloseWindow(g_a);
}

int main(void)
{
    int i;

    if (!setup())
        return 20;
    CloseWindow(g_a);
    for (i = 0; i < 8; i++)
        one(i & 1 ? "sized" : "dragged", (i & 2) != 0, i & 1, (i & 4) != 0);
    g_a = window(20, 60, TRUE);
    cleanup();
    return 0;
}
