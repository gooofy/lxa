/*
 * Probe (Phase 281): a console unit opened on a window that still shows the
 * cursor and text of an earlier unit.
 */
#include "conmap.h"

static void run(const char *name, const char *before)
{
    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 72, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    if (!w)
        return;
    Delay(25);
    if (!con_open())
        return;
    con(before);
    con_state("first unit");
    con_close();
    probe_s("closed"); con_map(); probe_ch('\n');
    if (!con_open())
        return;
    con_state("reopened");
    con("E");
    con_state("E");
    con("\n");
    con_state("LF");
    con("\2332;3H");
    con_state("moved to 2;3");
    con("\2330 p");
    con_state("cursor off");
    con_close();
    if (!con_open())
        return;
    con_state("reopened");
    con_close();
    CloseWindow(w);
}

/* does opening a unit clear what the program drew? */
static void drawn(const char *name, ULONG gzz)
{
    LONG x, y, x0, y0, x1, y1, n = 0;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 77, WA_Height, 50,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, WA_GimmeZeroZero, gzz, TAG_END);
    if (!w)
        return;
    Delay(25);
    x0 = cm_x0();
    y0 = cm_y0();
    x1 = x0 + w->Width - w->BorderLeft - w->BorderRight - 1;
    y1 = y0 + w->Height - w->BorderTop - w->BorderBottom - 1;
    SetAPen(w->RPort, 1);
    RectFill(w->RPort, x0, y0, x1, y1);
    if (!con_open())
        return;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            n += ReadPixel(w->RPort, x, y) != 0;
    P_LONG("pixels", (x1 - x0 + 1) * (y1 - y0 + 1));
    P_LONG("not cleared (cursor: 64)", n);
    con_close();
    CloseWindow(w);
}

int main(void)
{
    if (!cm_init())
        return 20;
    run("cursor at home", "");
    run("cursor on a letter at home", "HHH\r");
    run("cursor elsewhere", "HHH\n");
    run("cursor off", "HHH\2330 p");
    drawn("drawn by the program, plain window", FALSE);
    drawn("drawn by the program, GimmeZeroZero window", TRUE);
    cm_exit();
    return 0;
}
