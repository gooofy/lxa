/*
 * Probe (Phase 281): cursor movement past the edges of a console unit, with
 * auto-scroll on and off (CSI > 1 h, CSI > 1 l).
 */
#include "conmap.h"

static const struct { const char *name, *s; } moves[] = {
    { "up", "\233A" }, { "up 2", "\2332A" }, { "up 9", "\2339A" },
    { "down", "\233B" }, { "down 2", "\2332B" }, { "down 9", "\2339B" },
    { "next line", "\233E" }, { "next line 2", "\2332E" },
    { "previous line", "\233F" }, { "previous line 2", "\2332F" },
    { "vertical tab", "\013" }, { "reverse index", "\215" }, { "index", "\204" },
    { "LF", "\n" }, { "NEL", "\205" },
    { "forward", "\233C" }, { "forward 9", "\2339C" },
    { "forward, LF", "\233C\n" }, { "forward 9, LF", "\2339C\n" }, { "forward 999, E", "\233999CE" },
    { "backward 999, E", "\233999DE" }, { "backward", "\233D" }, { "backward 9", "\2339D" }, { "backspace", "\b" },
    { "LF after CSI 20l", "\23320l\n\23320h" },
};

static void run(const char *name, const char *pos)
{
    int i;

    P_SECTION(name);
    for (i = 0; i < (int)(sizeof(moves) / sizeof(moves[0])); i++) {
        con("\fH\nHH\nHHH\nHHHH");
        con(pos);
        con(moves[i].s);
        con_state(moves[i].name);
    }
}

/* the pen of the last cell of every row, after the background was set to 2 */
static void background(const char *name, const char *s)
{
    int y;

    con("\fH\nHH\nHHH\nHHHH\2330;42m");
    con(s);
    probe_s(name);
    probe_s(" = ");
    for (y = 0; y < 4; y++)
        probe_ch('0' + ReadPixel(w->RPort, w->BorderLeft + 47, w->BorderTop + y * 8 + 4));
    probe_ch('\n');
    con("\2330m");
}

int main(void)
{
    if (!cm_init())
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 56, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    if (!w)
        return 20;
    Delay(25);
    if (!con_open())
        return 20;
    run("first row, column 1", "\2331;1H");
    run("first row, last column", "\2331;6H");
    run("second row, column 1", "\2332;1H");
    run("last row, column 1", "\2334;1H");
    run("last row, last column", "\2334;6H");
    P_SECTION("background pen 2");
    background("LF in the last row", "\n");
    background("up in the first row", "\2331;1H\233A");
    background("insert line", "\2332;1H\233L");
    background("delete line", "\2332;1H\233M");
    background("insert character", "\2332;6H\233@");
    background("delete character", "\2332;1H\233P");
    background("erase to end of line", "\2332;1H\233K");
    background("erase to end of display", "\2333;1H\233J");
    background("form feed", "\f");
    P_SECTION("background pen 2, default background CSI >1m");
    background("set only", "\233>1m");
    background("LF in the last row", "\233>1m\n");
    background("insert line", "\233>1m\2332;1H\233L");
    background("erase to end of line", "\233>1m\2332;1H\233K");
    background("form feed", "\233>1m\f");
    background("form feed after CSI 0m", "\233>1m\2330m\f");
    background("written after CSI 0m", "\233>1m\2330m\2332;6HH");
    background("spaces after CSI 0m", "\233>1m\2330m\2332;6H \2331;1H");
    background("CSI >0m", "\233>1m\233>0m\f");
    con("\233>0m\f");
    con("\233?7l");
    run("no auto-wrap, second row, column 1", "\2332;1H");
    run("no auto-wrap, last column", "\2332;6H");
    con("\233?7h");
    con("\233>1l");
    run("no auto-scroll, first row", "\2331;2H");
    run("no auto-scroll, last row", "\2334;2H");
    P_SECTION("no auto-scroll, text past the last row");
    con("\f\2334;5HEEE");
    con_state("EEE");
    con("\fH\n\n\n\n\nE\nE");
    con_state("line feeds");
    con_close();
    CloseWindow(w);
    cm_exit();
    return 0;
}
