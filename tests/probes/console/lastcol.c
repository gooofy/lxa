/*
 * Probe (Phase 281): the cursor after a character in the last column, and what
 * control characters, cursor movement and a further character do there; with
 * auto-wrap on and off, in the first and in the last row (which scrolls).
 */
#include "conmap.h"

static const struct { const char *name, *s; } after[] = {
    { "nothing", "" },
    { "LF", "\n" },
    { "LF LF", "\n\n" },
    { "CR", "\r" },
    { "CR LF", "\r\n" },
    { "LF with CSI 20l", "\23320l\n\23320h" },
    { "CR LF with CSI 20l", "\23320l\r\n\23320h" },
    { "backspace", "\b" },
    { "backspace twice", "\b\b" },
    { "backspace, E", "\bE" },
    { "E", "E" },
    { "E LF", "E\n" },
    { "LF E", "\nE" },
    { "CR E", "\rE" },
    { "tab", "\t" },
    { "tab E", "\tE" },
    { "vertical tab", "\013" },
    { "index", "\204" },
    { "next line", "\205" },
    { "reverse index", "\215" },
    { "cursor up", "\233A" },
    { "cursor up, E", "\233AE" },
    { "cursor down", "\233B" },
    { "cursor forward", "\233C" },
    { "cursor backward", "\233D" },
    { "cursor backward, E", "\233DE" },
    { "cursor next line", "\233E" },
    { "cursor previous line", "\233F" },
    { "erase to end of line", "\233K" },
    { "erase to end of display", "\233J" },
    { "insert character", "\233@" },
    { "delete character", "\233P" },
    { "insert line", "\233L" },
    { "delete line", "\233M" },
    { "bold", "\2331m\2330m" },
    { "form feed", "\f" },
    { "two lines down (E)", "\2332E" },
    { "two lines up (F)", "\2332F" },
    { "two up (A)", "\2332A" },
    { "home", "\233H" },
    { "same position", "\2332;1H" },
    { "cursor off and on", "\2330 p\233 p" },
    { "bell", "\007" },
    { "up and down", "\233A\233B" },
    { "away and back (H)", "\233H\2332;1H" },
    { "forward and backward", "\233C\233D" },
};

/* `then` follows in a write of its own: is the wrap still pending? */
static void run(const char *name, const char *setup, const char *then)
{
    int i;

    P_SECTION(name);
    for (i = 0; i < (int)(sizeof(after) / sizeof(after[0])); i++) {
        con("\f\2332;1HE");
        con(setup);
        con("HHHHHH");
        con(after[i].s);
        if (then)
            con(then);
        probe_s(after[i].name);
        con_report();
        con_state("");
    }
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
    P_LONG("cu_XMax", cu->cu_XMax);
    P_LONG("cu_YMax", cu->cu_YMax);
    run("auto-wrap, first row", "\2331;1H", NULL);
    run("auto-wrap, last row", "\2334;1H", NULL);
    run("auto-wrap, first row, then LF", "\2331;1H", "\n");
    con("\233?7l");
    run("no auto-wrap, first row", "\2331;1H", NULL);
    run("no auto-wrap, last row", "\2334;1H", NULL);
    con("\233?7h");
    con_close();
    CloseWindow(w);
    cm_exit();
    return 0;
}
