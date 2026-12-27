/*
 * Several tasks open, close, draw, refresh, write to consoles and change menus
 * and assigns, while the menu button is pressed, released, pressed twice and
 * lost at random.  The argument is the seed of the random numbers and the
 * seconds follow it.  In the end every task is done, every layer is free and
 * the screen can be closed.
 */
#include "../../probes/intuition/menusess.h"

#include <dos/dosextens.h>
#include <stdlib.h>

#define TASKS 7

static volatile BOOL g_stop;
static volatile int g_running;
static volatile ULONG g_rounds[TASKS];
static ULONG g_seed;
static struct Menu g_other = { NULL, 0, 0, 90, 10, MENUENABLED, (BYTE *)"Other", &g_item };

/* each task has numbers of its own */
static ULONG rnd(ULONG *seed, ULONG n)
{
    *seed = *seed * 1103515245UL + 12345;
    return (*seed >> 16) % n;
}

static struct Window *a_window(ULONG *seed)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, rnd(seed, 400), WA_Top,
                                      12 + rnd(seed, 140), WA_Width, 120 + rnd(seed, 100), WA_Height,
                                      40 + rnd(seed, 60), WA_Activate, rnd(seed, 2), WA_DragBar, TRUE,
                                      WA_DepthGadget, TRUE, rnd(seed, 2) ? WA_SimpleRefresh : WA_SmartRefresh, TRUE,
                                      WA_IDCMP, IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW |
                                      (rnd(seed, 4) ? 0 : IDCMP_MENUVERIFY), TAG_END);

    if (w)
        SetMenuStrip(w, &g_menu);
    return w;
}

static void answer(struct Window *w)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
        ReplyMsg((struct Message *)m);
}

static void draw(struct Window *w, ULONG *seed)
{
    LONG x = 5 + rnd(seed, 60), y = 12 + rnd(seed, 10);

    SetAPen(w->RPort, rnd(seed, 4));
    RectFill(w->RPort, x, y, x + rnd(seed, 40), y + rnd(seed, 15));
    Move(w->RPort, x, y + 8);
    Text(w->RPort, (STRPTR)"stress", 6);
}

static void opener(ULONG *seed)
{
    struct Window *w = a_window(seed);

    if (!w)
        return;
    draw(w, seed);
    Delay(rnd(seed, 6));
    answer(w);
    if (rnd(seed, 3) == 0)
        ClearMenuStrip(w);
    CloseWindow(w);
}

/* two windows of its own: refreshes one and draws in the other meanwhile */
static struct Window *g_pair[2];

static void refresher(ULONG *seed)
{
    int i = rnd(seed, 2);

    if (!g_pair[0]) {
        g_pair[0] = a_window(seed);
        g_pair[1] = a_window(seed);
    }
    BeginRefresh(g_pair[i]);
    draw(g_pair[i], seed);
    Delay(rnd(seed, 4));
    draw(g_pair[!i], seed);
    EndRefresh(g_pair[i], TRUE);
    answer(g_pair[0]);
    answer(g_pair[1]);
    Delay(rnd(seed, 4));
}

static struct Window *g_menus;

static void menu_changer(ULONG *seed)
{
    if (!g_menus)
        g_menus = a_window(seed);
    switch (rnd(seed, 7)) {
    case 0: ClearMenuStrip(g_menus); break;
    case 1: SetMenuStrip(g_menus, &g_other); break;
    case 2: ResetMenuStrip(g_menus, &g_menu); break;
    case 3: OffMenu(g_menus, FULLMENUNUM(0, 0, NOSUB)); break;
    case 4: OnMenu(g_menus, FULLMENUNUM(0, 0, NOSUB)); break;
    case 5: ActivateWindow(g_menus); break;
    case 6: ModifyIDCMP(g_menus, g_menus->IDCMPFlags ^ IDCMP_MENUVERIFY); break;
    }
    answer(g_menus);
    Delay(rnd(seed, 5));
}

static void assigner(ULONG *seed)
{
    struct DevProc *dp;

    switch (rnd(seed, 3)) {
    case 0: AssignLate((STRPTR)"MSTRESS", (STRPTR)"RAM:"); break;
    case 1: AssignLock((STRPTR)"MSTRESS", Lock((STRPTR)"RAM:", SHARED_LOCK)); break;
    case 2: AssignPath((STRPTR)"MSTRESS", (STRPTR)"RAM:"); break;
    }
    dp = GetDeviceProc((STRPTR)"MSTRESS:", NULL);
    Delay(rnd(seed, 3));
    FreeDeviceProc(dp);
    AssignLock((STRPTR)"MSTRESS", 0);
}

/* a console.device unit on a window of its own */
static void console(ULONG *seed)
{
    static char text[] = "some text for the console\nand more\n";
    struct Window *w = a_window(seed);
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    int i;

    if (!w || !io)
        return;
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (!OpenDevice((STRPTR)"console.device", 0, (struct IORequest *)io, 0)) {
        for (i = rnd(seed, 6); i >= 0 && !g_stop; i--) {
            io->io_Command = CMD_WRITE;
            io->io_Data = (APTR)text;
            io->io_Length = sizeof(text) - 1;
            DoIO((struct IORequest *)io);
            answer(w);
            Delay(rnd(seed, 4));
        }
        CloseDevice((struct IORequest *)io);
    }
    CloseWindow(w);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
}

/* moves its window about and changes its place in the row */
static struct Window *g_mover;

static void mover(ULONG *seed)
{
    if (!g_mover)
        g_mover = a_window(seed);
    switch (rnd(seed, 3)) {
    case 0: WindowToFront(g_mover); break;
    case 1: WindowToBack(g_mover); break;
    case 2: MoveWindow(g_mover, g_mover->LeftEdge > 100 ? -20 : 20, 0); break;
    }
    draw(g_mover, seed);
    answer(g_mover);
    Delay(1 + rnd(seed, 5));
}

/* activates the window with the menus when the user wants it: the user himself must
 * not wait for the menus to go */
static volatile BOOL g_activate;

static void activator(ULONG *seed)
{
    if (g_activate) {
        g_activate = FALSE;
        ActivateWindow(g_a);
    }
    Delay(1);
}

static void (*const g_work[TASKS])(ULONG *) = { opener, refresher, menu_changer, assigner, console, mover, activator };
static volatile int g_next;

static void worker(void)
{
    int me = g_next;
    ULONG seed = g_seed * 7919 + me * 104729;

    g_next = -1;
    while (!g_stop) {
        g_work[me](&seed);
        g_rounds[me]++;
    }
    Forbid();
    g_running--;
}

/* menus are shown on the screen, or the button is held for a window without */
static BOOL any_menus(void)
{
    struct Window *w;

    Forbid();
    for (w = g_s->FirstWindow; w && !(w->Flags & WFLG_MENUSTATE); w = w->NextWindow)
        ;
    Permit();
    return w != NULL;
}

int main(int argc, char **argv)
{
    struct DateStamp now;
    LONG end, t;
    ULONG seed, presses = 0, shown = 0, active = 0, n = 0;
    int i;

    seed = g_seed = argc > 1 ? atoi(argv[1]) : 1;
    if (!setup())
        return 20;
    for (i = 0; i < TASKS; i++) {
        g_running++;
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, NP_Name, (ULONG)"stress", TAG_END);
        while (g_next != -1)
            Delay(1);
    }

    DateStamp(&now);
    end = now.ds_Minute * 3000 + now.ds_Tick + (argc > 2 ? atoi(argv[2]) : 20) * 50;
    do {
        switch (rnd(&seed, 12)) {
        case 0: case 1: case 2: case 10:
            presses++;
            if (rnd(&seed, 4) && !any_menus()) {
                /* the button may still be held for a window without menus */
                event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
                g_activate = TRUE;
                Delay(2);
            }
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
            /* mostly he waits for them: the layers may be busy */
            for (i = rnd(&seed, 4) ? 25 : 0; i && !any_menus(); i--)
                Delay(1);
            break;                  /* also twice, and never released */
        case 3: case 4:
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            break;
        case 6:
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
            Delay(rnd(&seed, 3));
            /* and released */
        case 7:
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            break;
        case 8:
            g_activate = TRUE;
            break;
        default:
            event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, rnd(&seed, 640), rnd(&seed, 3) ? rnd(&seed, 256) : 4);
        }
        Delay(rnd(&seed, 4));
        if (g_n >= EVENTS - 1 && !finish_events()) {
            printf("FAIL: input.device hangs\n");
            return 20;
        }
        n++;
        shown += any_menus() && !layers_free();
        active += IntuitionBase->ActiveWindow && IntuitionBase->ActiveWindow->WScreen == g_s;
        DateStamp(&now);
        t = now.ds_Minute * 3000 + now.ds_Tick;
    } while (t < end);

    /* the user lets go */
    if (!finish_events()) {
        printf("FAIL: input.device hangs\n");
        return 20;
    }
    up();
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    g_stop = TRUE;
    for (t = 0; t < 500 && g_running; t++)
        Delay(1);
    printf("%s: %d tasks still run\n", g_running ? "FAIL" : "PASS", g_running);
    printf("%s: %lu presses, input.device goes on\n", finish_events() ? "PASS" : "FAIL", (unsigned long)presses);
    if (g_running)
        return 20;
    for (i = 0; i < TASKS; i++)
        if (g_rounds[i] < 5)
            printf("FAIL: task %d did nothing\n", i);
    CloseWindow(g_pair[0]);
    CloseWindow(g_pair[1]);
    CloseWindow(g_menus);
    CloseWindow(g_mover);
    printf("%s: the layers are free\n", layers_free() ? "PASS" : "FAIL");
    printf("%s: only the two windows are left\n",
           g_s->FirstWindow && g_s->FirstWindow->NextWindow && !g_s->FirstWindow->NextWindow->NextWindow ? "PASS" : "FAIL");
    ActivateWindow(g_a);
    Delay(5);
    down();
    printf("%s: menus afterwards\n", menus() ? "PASS" : "FAIL");
    up();
    /* else this is no test: at least every fifth time that it was looked at */
    printf("%s: menus were shown\n", shown * 5 >= n ? "PASS" : "FAIL");
    printf("%lu times: %lu menus, %lu active\n", n, shown, active);
    printf("rounds %lu %lu %lu %lu %lu %lu\n", (unsigned long)g_rounds[0], (unsigned long)g_rounds[1],
           (unsigned long)g_rounds[2], (unsigned long)g_rounds[3], (unsigned long)g_rounds[4], (unsigned long)g_rounds[5]);
    finish_events();
    cleanup();
    return 0;
}
