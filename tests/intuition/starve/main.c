/*
 * Two tasks draw in two windows of a screen without a pause, so that one of the
 * layers is locked at nearly every moment.  How long do those wait who need all
 * layers at once: a program that opens, moves and closes a window, the menu
 * button, a drag by the title bar?  And how long does each of the drawing tasks
 * wait meanwhile?
 *
 * Arguments: what the tasks draw (text, fill, both), the priority of the
 * program (theirs is 0), and the longest times allowed, in ticks, for
 * OpenWindow(), MoveWindow(), CloseWindow(), the menu button, a drag, and
 * between two drawing calls of one task (0: only print them).  Runs on AmigaOS
 * 3.1, too.
 */
#include "../../probes/intuition/menusess.h"
#include <graphics/gfxmacros.h>
#include <stdlib.h>

#define ROUNDS 12
#define DRAWERS 2

enum { T_OPEN, T_MOVE, T_CLOSE, T_MENU, T_DRAG, T_DRAW, T_KINDS };

static const char *const g_name[T_KINDS] = { "OpenWindow", "MoveWindow", "CloseWindow", "the menu button", "a drag",
                                           "a drawing task" };
static LONG g_longest[T_KINDS], g_sum[T_KINDS];

static struct Window *g_draws[DRAWERS];
static volatile int g_next, g_running;
static volatile BOOL g_stop, g_count;
static volatile ULONG g_calls[DRAWERS];
static BOOL g_fill, g_write;

static LONG ticks(void)
{
    struct DateStamp d;

    DateStamp(&d);
    return d.ds_Days * 24 * 60 * 3000 + d.ds_Minute * 3000 + d.ds_Tick;
}

/* before each call: the drawing tasks are in the middle of their work again */
static LONG begins(void)
{
    Delay(2);
    return ticks();
}

static void note(int what, LONG since)
{
    LONG t = ticks() - since;

    Forbid();
    g_sum[what] += t;
    if (t > g_longest[what])
        g_longest[what] = t;
    Permit();
}

static void drawer(void)
{
    int me = g_next;
    struct RastPort *rp = g_draws[me]->RPort;
    LONG last = ticks();
    BOOL fill = g_fill && (!g_write || me);

    SetAPen(rp, 1 + me);
    g_next = -1;
    while (!g_stop) {
        if (fill)
            RectFill(rp, 5, 15, 190, 75);
        else {
            Move(rp, 10, 30);
            Text(rp, (STRPTR)"hello world", 11);
        }
        g_calls[me]++;
        if (g_count)
            note(T_DRAW, last);
        last = ticks();
    }
    Forbid();
    g_running--;
}

/* the events so far are done; FALSE: not within 60 seconds */
static BOOL events_done(void)
{
    LONG t = ticks();

    while (g_n) {
        while (!CheckIO((struct IORequest *)g_req[g_n - 1]))
            if (ticks() - t > 3000)
                return FALSE;
            else
                Delay(1);
        WaitIO((struct IORequest *)g_req[--g_n]);
    }
    return TRUE;
}

static void mouse(UWORD code, UWORD bits)
{
    event(IECLASS_RAWMOUSE, code, IEQUALIFIER_RELATIVEMOUSE | bits, 0, 0);
}

static BOOL a_menu(void)
{
    LONG t = begins();

    mouse(IECODE_RBUTTON, IEQUALIFIER_RBUTTON);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);       /* what the user does next */
    if (!events_done())
        return FALSE;
    note(T_MENU, t);
    mouse(IECODE_RBUTTON | IECODE_UP_PREFIX, 0);
    return events_done();
}

static BOOL a_drag(int to)
{
    int x = g_a->LeftEdge;
    LONG t = begins();

    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x + 60, g_a->TopEdge + 3);
    mouse(IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x + 60 + to, g_a->TopEdge + 3);
    mouse(IECODE_LBUTTON | IECODE_UP_PREFIX, 0);
    while (g_a->LeftEdge == x)
        if (ticks() - t > 3000)
            return FALSE;
        else
            Delay(1);
    if (!events_done())
        return FALSE;
    note(T_DRAG, t);
    return TRUE;
}

static BOOL a_window(void)
{
    LONG t = begins();
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 100, WA_Top, 40, WA_Width, 200,
                                      WA_Height, 150, WA_Activate, FALSE, TAG_END);

    if (!w)
        return FALSE;
    note(T_OPEN, t);
    t = begins();
    MoveWindow(w, 5, 5);
    while (w->LeftEdge == 100)          /* 3.1's MoveWindow() does not wait */
        Delay(1);
    note(T_MOVE, t);
    t = begins();
    CloseWindow(w);
    note(T_CLOSE, t);
    return TRUE;
}

int main(int argc, char **argv)
{
    BOOL ok = TRUE;
    int i, pri;

    if (argc < 3 || !setup())
        return 20;
    g_fill = strcmp(argv[1], "text") != 0;
    g_write = strcmp(argv[1], "fill") != 0;
    pri = atoi(argv[2]);
    for (i = 0; i < DRAWERS; i++)
        g_draws[i] = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20 + i * 200, WA_Top, 150,
                                    WA_Width, 198, WA_Height, 80, WA_Activate, FALSE, TAG_END);
    for (i = 0; i < DRAWERS; i++) {
        g_running++;
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)drawer, NP_StackSize, 16384, NP_Name, (ULONG)"drawer", NP_Priority, 0,
                          TAG_END);
        while (g_next != -1)
            Delay(1);
    }
    SetTaskPri(FindTask(NULL), pri);
    Delay(10);
    for (i = 0; i < DRAWERS; i++)
        g_calls[i] = 0;
    g_count = TRUE;
    for (i = 0; i < ROUNDS && ok; i++) {
        ok = a_window();
        SetTaskPri(FindTask(NULL), 1);          /* the user is not a program */
        ok = ok && a_menu() && a_drag(i & 1 ? -10 : 10);
        SetTaskPri(FindTask(NULL), pri);
    }
    g_count = FALSE;
    g_stop = TRUE;
    if (!ok) {
        printf("FAIL: waits for more than a minute in round %d\n", i);
        return 20;
    }
    SetTaskPri(FindTask(NULL), -1);
    while (g_running)
        Delay(1);
    for (i = 0; i < T_KINDS; i++) {
        LONG limit = argc > 3 + i ? atoi(argv[3 + i]) : 0;

        printf("%s: %s: longest %ld", !limit ? "    " : g_longest[i] <= limit ? "PASS" : "FAIL", g_name[i],
               g_longest[i]);
        if (i < T_DRAW)
            printf(", all %ld", g_sum[i]);
        printf("\n");
    }
    printf("    calls %lu %lu\n", g_calls[0], g_calls[1]);
    printf("%s: both tasks draw\n", g_calls[0] > ROUNDS && g_calls[1] > ROUNDS ? "PASS" : "FAIL");
    for (i = 0; i < DRAWERS; i++)
        CloseWindow(g_draws[i]);
    printf("%s: layers free afterwards\n", finish_events() && layers_free() ? "PASS" : "FAIL");
    cleanup();
    printf("PASS: end: \n");
    return 0;
}
