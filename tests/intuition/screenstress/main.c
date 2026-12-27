/*
 * Three tasks open a screen with an active window, draw, refresh and close both
 * again, all the time: each of them deactivates and draws the window of another
 * task, which is closing it.  A fourth refreshes a window on one screen and
 * draws on another one meanwhile.  The user types and, unless the second
 * argument is "nomenu", presses the menu button.  The first argument is the seed.
 */
#include "../../probes/intuition/menusess.h"
#include <stdlib.h>

#define TASKS 4

static volatile BOOL g_stop;
static volatile int g_running, g_next;
static volatile ULONG g_rounds[TASKS];
static ULONG g_seed, g_shown;

static ULONG rnd(ULONG *seed, ULONG n)
{
    *seed = *seed * 1103515245UL + 12345;
    return (*seed >> 16) % n;
}

static void answer(struct Window *w)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
        ReplyMsg((struct Message *)m);
}

static BOOL a_round(ULONG *seed)
{
    UBYTE buf[20] = "", undo[20];
    struct StringInfo si = { buf, undo, 0, sizeof(buf) };
    struct Gadget gad = { NULL, 100, 20, 100, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET,
                          NULL, NULL, NULL, 0, (APTR)&si, 1, NULL };
    struct Screen *s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    struct Window *w;

    if (!s)
        return FALSE;
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 20, WA_Top, 30, WA_Width, 600, WA_Height, 200,
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)&gad,
                       WA_IDCMP, IDCMP_MENUPICK | (rnd(seed, 3) ? 0 : IDCMP_MENUVERIFY),
                       rnd(seed, 2) ? WA_SimpleRefresh : WA_SmartRefresh, TRUE, TAG_END);
    if (w) {
        SetMenuStrip(w, &g_menu);
        if (rnd(seed, 2))
            ActivateGadget(&gad, w, NULL);
        Delay(rnd(seed, 8));
        g_shown += (w->Flags & WFLG_MENUSTATE) != 0;
        answer(w);
        if (rnd(seed, 2)) {
            BeginRefresh(w);
            Delay(rnd(seed, 3));
            RectFill(w->RPort, 20, 40, 50, 60);
            EndRefresh(w, TRUE);
        }
        if (rnd(seed, 3) == 0)
            ClearMenuStrip(w);
        CloseWindow(w);
    }
    while (!CloseScreen(s))
        Delay(1);
    return w != NULL;
}

/* a window on a screen of its own, refreshed while g_b is drawn in */
static struct Screen *g_t;
static struct Window *g_w;

static BOOL across(ULONG *seed)
{
    BeginRefresh(g_w);
    Delay(rnd(seed, 3));
    RectFill(g_b->RPort, 20, 20, 40, 40);
    EndRefresh(g_w, TRUE);
    answer(g_w);
    if (rnd(seed, 3) == 0)
        ActivateWindow(rnd(seed, 2) ? g_w : g_a);
    Delay(rnd(seed, 4));
    return TRUE;
}

static void worker(void)
{
    int me = g_next;
    ULONG seed = g_seed * 77 + me * 999;

    g_next = -1;
    while (!g_stop)
        g_rounds[me] += me == TASKS - 1 ? across(&seed) : a_round(&seed);
    Forbid();
    g_running--;
}

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
}

int main(int argc, char **argv)
{
    BOOL nomenu = argc > 2;
    ULONG seed;
    int i, n;

    seed = g_seed = argc > 1 ? atoi(argv[1]) : 1;
    if (!setup())
        return 20;
    g_t = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Top, 150, TAG_END);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_t, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                         WA_SimpleRefresh, TRUE, WA_IDCMP, IDCMP_MENUPICK, TAG_END);
    SetMenuStrip(g_w, &g_menu);
    for (i = 0; i < TASKS; i++) {
        g_running++;
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, NP_Name, (ULONG)"stress", TAG_END);
        while (g_next != -1)
            Delay(1);
    }
    for (n = 0; n < 300; n++) {
        switch (rnd(&seed, nomenu ? 2 : 8)) {
        case 0:
            event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
            break;
        case 1:
            Delay(1);
            break;
        case 2: case 3: case 4:
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
            break;
        case 5: case 6:
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            break;
        case 7:
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            break;
        }
        Delay(rnd(&seed, 4));
        if (g_n >= EVENTS - 2 && !finish_events())
            break;
    }
    check("input.device goes on", finish_events());
    if (n < 300)
        return 20;
    up();
    g_stop = TRUE;
    for (i = 0; i < 500 && g_running; i++)
        Delay(1);
    check("all tasks are done", !g_running);
    if (g_running)
        return 20;
    for (i = 0; i < TASKS; i++)
        check("the task did something", g_rounds[i] >= 30);
    check("menus were shown", nomenu || g_shown >= 10);
    check("the layers are free", layers_free() && screen_free(g_t));
    CloseWindow(g_w);
    check("the screens are closed", CloseScreen(g_t));
    printf("rounds %lu %lu %lu %lu, menus %lu\n", (unsigned long)g_rounds[0], (unsigned long)g_rounds[1],
           (unsigned long)g_rounds[2], (unsigned long)g_rounds[3], (unsigned long)g_shown);
    ActivateWindow(g_a);
    Delay(5);
    down();
    check("menus afterwards", menus());
    up();
    finish_events();
    cleanup();
    return 0;
}
