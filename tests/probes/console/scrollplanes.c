/*
 * Probe (Phase 281): which bitplanes a console unit scrolls and fills.  A
 * window on an 8-colour screen is filled with rows of pens 7 and 0 behind the
 * unit's back after some control sequences; then one operation runs.  Each
 * line shows the pens in the middle of the eight rows afterwards, and
 * cu_Mask.  KickPascal's status line stays behind that way when its compiler
 * scrolls the window.
 */
#include "conmap.h"

static struct Screen *scr;
static LONG at_x = 100;

static void show(const char *name)
{
    LONG y;

    probe_s("  ");
    probe_s(name);
    probe_s(": ");
    for (y = 0; y < 8; y++)
        probe_ch('0' + ReadPixel(w->RPort, at_x, y * 8 + 1));
    ps_kv("mask", (UBYTE)cu->cu_Mask);
    probe_ch('\n');
}

static void fill(void)
{
    LONG y;

    for (y = 0; y < 8; y++) {
        SetAPen(w->RPort, y & 1 ? 0 : 7);
        RectFill(w->RPort, 0, y * 8, 159, y * 8 + 7);
    }
}

static int unit_open(void)
{
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 20, WA_Width, 160,
                       WA_Height, 64, WA_Borderless, TRUE, WA_Activate, TRUE, TAG_END);
    return w && con_open();
}

static void unit_close(void)
{
    con_close();
    CloseWindow(w);
}

/* pre: before the window is filled; act: the operation */
static void one(const char *name, const char *pre, const char *act)
{
    if (!unit_open())
        return;
    con("\2330 p");                 /* no cursor */
    con(pre);
    fill();
    con(act);
    show(name);
    unit_close();
}

#define LF "\2338;1H\n"

int main(void)
{
    if (!cm_init())
        return 20;
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 3, SA_DisplayID, 0x8000,
                         SA_Quiet, TRUE, TAG_END);
    if (!scr)
        return 20;

    P_SECTION("operations of a new unit");
    one("line feed", "", LF);
    one("reverse index", "", "\2331;1H\215");
    one("scroll up", "", "\2332S");
    one("scroll down", "", "\2332T");
    one("insert line", "", "\2333;1H\233L");
    one("delete line", "", "\2333;1H\233M");
    one("insert character", "", "\2331;1H\23320@");
    one("delete character", "", "\2331;1H\23320P");
    one("erase line", "", "\2331;1H\233K");
    one("erase display", "", "\2333;1H\233J");
    one("clear", "", "\f");
    at_x = 1;
    one("text", "", "\2331;1HE");
    at_x = 7;
    one("text's background", "", "\2331;1HE");
    at_x = 100;

    P_SECTION("line feed after a colour was set");
    one("pen 0", "\23330m", LF);
    one("pen 1", "\23331m", LF);
    one("pen 2", "\23332m", LF);
    one("pen 3", "\23333m", LF);
    one("pen 4", "\23334m", LF);
    one("cell colour 2", "\23342m", LF);
    one("cell colour 4", "\23344m", LF);
    one("background 2", "\233>2m", LF);
    one("background 4", "\233>4m", LF);
    one("inverse", "\2337m", LF);
    one("bold", "\2331m", LF);
    one("concealed", "\2338m", LF);
    one("pen 2 with text", "\23332mE", LF);

    P_SECTION("... and taken back");
    one("pen 2, 1", "\23332m\23331m", LF);
    one("pen 2, text, 1", "\23332mE\23331m", LF);
    one("pen 2, 39", "\23332m\23339m", LF);
    one("pen 2, 0m", "\23332m\2330m", LF);
    one("cell colour 2, 0m", "\23342m\2330m", LF);
    one("background 2, 0", "\233>2m\233>0m", LF);
    one("pen 4, text, 0m, clear", "\23334mE\2330m\f", LF);
    one("pen 4, text, 0m, home, erase", "\23334mE\2330m\233H\233J", LF);
    one("pen 4, text, 0m, erase from row 2", "\23334mE\2330m\2332;1H\233J", LF);
    one("pen 4, text, 0m, erase from column 2", "\23334mE\2330m\2331;2H\233J", LF);
    one("pen 4, text, 0m, erase line", "\23334mE\2330m\2331;1H\233K", LF);
    one("pen 4, home, erase", "\23334mE\233H\233J", LF);
    one("pen 4, clear, 0m", "\23334m\f\2330m", LF);
    one("cell colour 4, clear", "\23344m\f", LF);
    one("pen 4, text, reset", "\23334mE\033c", "\2330 p" LF);
    one("pen 2, 4, 1", "\23332m\23334m\23331m", LF);

    P_SECTION("other operations after pen 2");
    one("scroll up", "\23332m", "\2332S");
    one("insert line", "\23332m", "\2333;1H\233L");
    one("insert character", "\23332m", "\2331;1H\23320@");
    one("erase line", "\23332m", "\2331;1H\233K");
    one("erase display", "\23332m", "\2333;1H\233J");
    one("clear", "\23332m", "\f");

    P_SECTION("and background 2");
    one("line feed", "\233>2m", LF);
    one("erase line", "\233>2m", "\2331;1H\233K");
    one("clear", "\233>2m", "\f");

    P_SECTION("reset");
    one("reset", "", "\2333;1H\033c");
    one("reset, pen 2, background 4", "\233>4m\23332m", "\2333;1H\033c");

    if (unit_open()) {
        con("\233>2m\23333;42;1;3;7m\2333;5H\033c");
        probe_s(" ");
        ps_kv("XCP", cu->cu_XCP);
        ps_kv("YCP", cu->cu_YCP);
        ps_kv("FgPen", cu->cu_FgPen);
        ps_kv("BgPen", cu->cu_BgPen);
        ps_kv("DrawMode", cu->cu_DrawMode);
        ps_kv("AlgoStyle", cu->cu_AlgoStyle);
        probe_ch('\n');
        unit_close();
    }

    P_SECTION("a visible cursor");
    one("line feed", "\233 p", LF);

    P_SECTION("the window's pens");
    if (unit_open()) {
        con("\2330 p");
        fill();
        SetAPen(w->RPort, 6);
        SetBPen(w->RPort, 5);
        w->RPort->Mask = 2;
        con(LF);
        w->RPort->Mask = 0xff;
        show("line feed");
        unit_close();
    }

    CloseScreen(scr);
    cm_exit();
    return 0;
}
