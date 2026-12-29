/*
 * Probe: how far may the pointer go between two presses of the menu button that
 * open the requester of SetDMRequest()?
 */
#include "dmreq.h"

/* how far may the pointer go between the presses? */
static void moved(WORD dx, WORD dy)
{
    printf("moved by %d,%d\n", dx, dy);
    down();
    move(60 + dx, 100 + dy, IEQUALIFIER_RBUTTON);
    printf("  menus %d", menus());
    up();
    down();
    printf(", pressed again: active %d, menus %d", (g_dm.Flags & REQACTIVE) != 0, menus());
    up();
    printf(", input goes on %d\n", finish_events());
    if (g_dm.Flags & REQACTIVE)
        EndRequest(&g_dm, g_a);
    move(60, 100, 0);
    finish_events();
    Delay(60);
    heard();
}

static void distances(void)
{
    static WORD d[][2] = { { 1, 0 }, { 8, 0 }, { 9, 0 }, { 10, 0 }, { 11, 0 }, { 12, 0 }, { 14, 0 }, { 16, 0 }, { -10, 0 }, { -11, 0 }, { -12, 0 },
                           { 0, 5 }, { 0, 6 }, { 0, -5 }, { 0, -6 }, { 9, 5 } };
    WORD i;

    for (i = 0; i < sizeof(d) / sizeof(d[0]); i++)
        moved(d[i][0], d[i][1]);
}

/* the same on a screen with other pixels */
static void screen(WORD width, WORD height, ULONG id)
{
    CloseWindow(g_a);
    CloseWindow(g_b);
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_Width, width, SA_Height, height, SA_Depth, 2, SA_DisplayID, id, TAG_END);
    g_b = window(100, 150, FALSE);
    g_a = window(20, 60, TRUE);
    SetDMRequest(g_a, init(&g_dm, 0));
    move(60, 100, 0);
    finish_events();
    Delay(5);
    printf("mode %04lx\n", id);
    moved(10, 0);
    moved(11, 0);
    moved(0, 5);
    moved(0, 6);
}

int main(void)
{
    if (!setup())
        return 20;
    heard();
    SetDMRequest(g_a, init(&g_dm, 0));
    distances();
    screen(320, 512, 0x0004);
    screen(1280, 256, 0x8020);
    cleanup();
    return 0;
}
