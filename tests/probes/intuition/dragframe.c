/*
 * Probe: the frame that shows where a window goes while the user drags or sizes
 * it.  Which pixels differ from the screen before, and in which planes: after the
 * press, after moves, at the limits of size and screen, on screens of several
 * modes and depths; and that everything is as before when it is gone.
 */
#include "menusess.h"
#include <graphics/gfxmacros.h>

/* rows of all planes, read without anything that could wait for a layer */
static ULONG *g_before, *g_now;
static WORD g_w, g_h, g_depth;

#define LONGS (g_w / 32)

static void grab(ULONG *to)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    WORD y, p;

    WaitBlit();
    for (y = 0; y < g_h; y++)
        for (p = 0; p < g_depth; p++, to += LONGS)
            CopyMem(bm->Planes[p] + (LONG)y * bm->BytesPerRow, to, g_w / 8);
}

/* the planes in which a pixel has changed */
static UBYTE changed(WORD x, WORD y)
{
    LONG at = (LONG)y * g_depth * LONGS + x / 32;
    UBYTE d = 0;
    WORD p;

    for (p = 0; p < g_depth; p++, at += LONGS)
        if ((g_before[at] ^ g_now[at]) & (0x80000000UL >> (x & 31)))
            d |= 1 << p;
    return d;
}

static BOOL row_changed(WORD y)
{
    LONG at = (LONG)y * g_depth * LONGS, n = (LONG)g_depth * LONGS;

    while (n--) {
        if (g_before[at] != g_now[at])
            return TRUE;
        at++;
    }
    return FALSE;
}

/* the runs of changed pixels in one row; returns a hash of them */
static ULONG runs(WORD y, BOOL print)
{
    ULONG h = 0;
    WORD x, from;

    if (!row_changed(y))
        return 0;
    for (x = 0; x < g_w; ) {
        UBYTE d = changed(x, y);

        if (!d) {
            x++;
            continue;
        }
        for (from = x; x < g_w && changed(x, y) == d; x++)
            ;
        h = h * 31 + from * 7 + x * 13 + d;
        if (print)
            printf(" %d-%d:%02x", from, x - 1, d);
    }
    return h;
}

/* rows that are alike in one line */
static void changes(const char *what)
{
    WORD y, from;
    ULONG h;

    grab(g_now);
    printf("%s\n", what);
    for (y = 0; y < g_h; ) {
        h = runs(y, FALSE);
        for (from = y; y < g_h && runs(y, FALSE) == h; y++)
            ;
        if (!h)
            continue;
        printf("  rows %d-%d:", from, y - 1);
        runs(from, TRUE);
        printf("\n");
    }
}

static struct Window *win(WORD x, WORD y, WORD w, WORD h)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_MinWidth, 60, WA_MinHeight, 30, WA_MaxWidth, 180, WA_MaxHeight, 90, WA_Activate, TRUE,
                          WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_Title, (ULONG)"Frame", WA_IDCMP,
                          IDCMP_MOUSEBUTTONS, TAG_END);
}

static void place(const char *what)
{
    printf("%s: %d,%d %dx%d, pointer %d,%d\n", what, g_a->LeftEdge, g_a->TopEdge, g_a->Width, g_a->Height,
           g_s->MouseX, g_s->MouseY);
}

static void one(const char *mode, ULONG id, WORD width, WORD height, WORD depth, BOOL brief)
{
    WORD x, y;

    printf("-- %s, %d planes\n", mode, depth);
    g_s = OpenScreenTags(NULL, SA_Width, width, SA_Height, height, SA_Depth, depth, SA_DisplayID, id, SA_Title,
                         (ULONG)"Screen", TAG_END);
    if (!g_s) {
        printf("no screen\n");
        return;
    }
    g_w = width;
    g_h = height;
    g_depth = depth;
    g_before = AllocVec((LONG)width / 8 * height * depth, MEMF_ANY);
    g_now = AllocVec((LONG)width / 8 * height * depth, MEMF_ANY);
    /* a background with all pens */
    for (x = 0; x < width; x += 16) {
        SetAPen(&g_s->RastPort, (x / 16) & ((1 << depth) - 1));
        RectFill(&g_s->RastPort, x, 30, x + 15, height - 1);
    }
    g_a = win(40, 50, 120, 60);
    move(80, 53, 0);
    finish_events();
    Delay(5);
    grab(g_before);
    button(IECODE_LBUTTON);
    changes("drag bar pressed");
    move(90, 60, IEQUALIFIER_LEFTBUTTON);
    changes("moved by 10,7");
    if (brief)
        goto out;
    move(80, 53, IEQUALIFIER_LEFTBUTTON);
    changes("and back");
    move(1, 1, IEQUALIFIER_LEFTBUTTON);
    changes("far to the upper left");
    move(width - 1, height - 1, IEQUALIFIER_LEFTBUTTON);
    changes("far to the lower right");
    place("still");
    down();
    changes("the menu button");
    place("then");
    up();
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    finish_events();
    changes("released");

    x = g_a->LeftEdge + g_a->Width - 4;
    y = g_a->TopEdge + g_a->Height - 3;
    move(x, y, 0);
    finish_events();
    grab(g_before);
    button(IECODE_LBUTTON);
    changes("sizing gadget pressed");
    move(x + 10, y + 7, IEQUALIFIER_LEFTBUTTON);
    changes("10,7 larger");
    move(x, y, IEQUALIFIER_LEFTBUTTON);
    changes("and back");
    move(41, 51, IEQUALIFIER_LEFTBUTTON);
    changes("smaller than it can be");
    move(width - 1, height - 1, IEQUALIFIER_LEFTBUTTON);
    changes("larger than it can be");
    place("still");
    down();
    changes("the menu button");
    place("then");
    up();
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    finish_events();
    changes("released");

    if (0) {
out:
        button(IECODE_LBUTTON | IECODE_UP_PREFIX);
        finish_events();
    }
    CloseWindow(g_a);
    CloseScreen(g_s);
    FreeVec(g_before);
    FreeVec(g_now);
}

int main(void)
{
    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    CloseScreen(g_s);
    one("hires", 0x8000, 320, 200, 2, FALSE);
    one("hires", 0x8000, 320, 200, 1, TRUE);
    one("lores", 0, 320, 200, 5, TRUE);
    one("hires laced", 0x8004, 320, 200, 3, TRUE);
    CloseDevice((struct IORequest *)g_req[0]);
    return 0;
}
