/*
 * Probe (Task S24): text that comes in one Write() and the same text one character
 * at a time: styles whose characters reach into the next cell, colours, wrapping
 * at the end of the line and without it, control characters and sequences in
 * between, scrolling, a spacing in the window's RastPort, a window that another one
 * covers.  3.1 draws what follows each other in a line at once, which shows with
 * italic and underlined characters.  Prints the unit's cursor and a hash of the
 * window's place on the screen after each.
 * A character of 128 or more that is the first of a Write(), or the first after a
 * control character or a sequence, is drawn by itself, and so are more of them right
 * behind it; after others, also in the line before, it belongs to them ("upper half
 * in bold and italic").
 * rdd: original look (prints hashes of text)
 * rdd: the look is in 0x[0-9a-f]{8}
 */
#include "conmap.h"

static const struct { const char *name, *s; } cases[] = {
    { "plain", "The quick brown fox" },
    { "whole line", "123456789_123456789_1234" },
    { "whole line and LF", "123456789_123456789_1234\nx" },
    { "two lines", "123456789_123456789_1234123456789_123456789_1234!" },
    { "bold", "\2331m_M_#@%_ _\2330m_ x" },
    { "italic", "a\2333m_/M_#@%_/ x\2330mx" },
    { "underlined", "\2334mjg_ yes\2330m no" },
    { "all styles", "a\2331;3;4mjg_/M_ yes\2330m no" },
    { "bold at the end", "\2331m123456789_123456789____\2330m" },
    { "colours", "a\23332;41mb c\23333;42md_\2337mef\2330m gh" },
    { "one plane, then two", "\2330;40mone\f\23331mtwo\23333mthree" },
    { "no wrap", "\233?7l123456789_123456789_12345678\233?7h" },
    { "no wrap, no scroll", "\233?7l\233>1l\n\n\n\n\n\n123456789_123456789_12345678\233>1h\233?7h" },
    { "tabs", "a\tb\tcc\tddd\teeee" },
    { "backspace", "abcdef\b\b\bX\b\bY" },
    { "controls", "a\001b\036c\032d\240e" },
    { "shift out", "a\016bcd\017e" },
    { "upper half", "\241\242\304\326\334\344\366\374\377" },
    { "CR", "abcdefgh\rXY" },
    { "insert", "abcdefgh\r\2333@XY" },
    { "ESC", "ab\033[1mcd\033[0mef\033cgh" },
    { "CSI cut", "ab\2331\001cdef" },
    { "scrolls", "1\n2\n3\n4\n5\n6\n7\n8 a longer line that wraps, too\n9\n" },
    { "scroll region", "1\n2\n3\n4\233H\2332T\2331Szzz" },
    { "line length", "\23310uabcdefghijklmno\233u" },
    { "offset", "\23317x\2335yabcdefghijklmnopqrstuvwxyz\233x\233y" },
};

/* Each after a Write() of its own that sets the style.  None reaches over the edges
 * of the first and last column, where 3.1 cuts text off: the last IN_COLUMN_0
 * strings are not for italic ones. */
static const char *const styles[] = { "\2331m", "\2334m", "\2333m", "\2331;3m" };
static const char *const upper[] = {
    "\245\241\245\241", "\245\\\245\\_", "\\\245\\\245", "_\334\334\334_", "\334\334_\334\334_",
    "\\\\\b\334\\\245\245", "\\\\\b\334\245\\\245\245", "\\\t\245\\\245", "\\\\\a\334\334\\", "\\\\\b\b\334\245_",
    "\\\\\2331C\334\\\245", "\\\\\23333m\334\245\\\245", "\\\016\\\\\017\334\\\334",
    "\\\\\n\334\\\245\245", "\\\\\r\334\245_", "123456789_123456789_1\\ \334\\\245", "123456789_123456789_1\334\240\334\245\\",
    "123456789_123456789_1\\\240\334\245\\", "123456789_123456789_12\2334l \334\\\245",
    "\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\334\240\334\334\334_",
};
#define IN_COLUMN_0 7

static struct Window *over;

static ULONG hash(void)
{
    struct BitMap *bm = w->RPort->BitMap;
    ULONG h = 0;
    LONG p, y;

    for (p = 0; p < 2; p++)
        for (y = 0; y < w->Height; y++)
            h = h * 33 + probe_hash(bm->Planes[p] + (w->TopEdge + y) * bm->BytesPerRow + w->LeftEdge / 8, w->Width / 8);
    return h;
}

static void bytes(const char *s)
{
    while (*s) {
        io->io_Command = CMD_WRITE;
        io->io_Data = (APTR)s++;
        io->io_Length = 1;
        DoIO((struct IORequest *)io);
    }
}

static void show(const char *name, const char *how)
{
    probe_s(name);
    probe_s(how);
    ps_kv("XCP", cu->cu_XCP);
    ps_kv("YCP", cu->cu_YCP);
    probe_ch(' ');
    probe_hex(hash(), 8);
    probe_ch('\n');
}

static void all(const char *name, int first, int n, WORD spacing)
{
    int i;

    P_SECTION(name);
    for (i = first; i < first + n; i++) {
        con("\2330m\23340m\f");
        w->RPort->TxSpacing = spacing;
        con(cases[i].s);
        show(cases[i].name, ": one write");
        con("\2330m\f");
        bytes(cases[i].s);
        show(cases[i].name, ": characters");
        w->RPort->TxSpacing = 0;
    }
}

static void upper_half(void)
{
    WORD st, i;

    P_SECTION("upper half in bold and italic");
    for (st = 0; st < (WORD)(sizeof(styles) / sizeof(styles[0])); st++)
        for (i = 0; i < (WORD)(sizeof(upper) / sizeof(upper[0])) - (st >= 2 ? IN_COLUMN_0 : 0); i++) {
            con("\2330m\f ");
            con(styles[st]);
            con(upper[i]);
            probe_dec(st);
            probe_ch(' ');
            probe_dec(i);
            show("", "");
        }
}

static int start(ULONG refresh, BOOL covered)
{
    w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 20, WA_Width, 200, WA_Height, 64, WA_Title, (ULONG)"C",
                       refresh, TRUE, WA_Activate, TRUE, TAG_END);
    if (!w)
        return 0;
    Delay(10);
    if (covered)
        over = OpenWindowTags(NULL, WA_Left, 43, WA_Top, 39, WA_Width, 70, WA_Height, 21, WA_Borderless, TRUE,
                              WA_Activate, FALSE, TAG_END);
    Delay(5);
    return con_open();
}

static void stop(void)
{
    con_close();
    CloseWindow(w);
}

int main(void)
{
    const int n = sizeof(cases) / sizeof(cases[0]);

    if (!cm_init())
        return 20;
    if (!start(WA_SmartRefresh, FALSE))
        return 20;
    all("smart refresh", 0, n, 0);
    all("spacing", 0, 6, 1);
    upper_half();
    stop();
    if (!start(WA_SmartRefresh, TRUE))
        return 20;
    all("covered, smart refresh", 0, 10, 0);
    con("\2330m\f");
    con(cases[4].s);
    con("\r\n");
    con(cases[22].s);
    CloseWindow(over);
    show("uncovered", "");
    stop();
    if (!start(WA_SimpleRefresh, TRUE))
        return 20;
    all("covered, simple refresh", 0, 10, 0);
    upper_half();
    CloseWindow(over);
    stop();
    cm_exit();
    return 0;
}
