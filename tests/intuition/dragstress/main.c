/*
 * First two tasks hang each other: one refreshes its window and waits for a
 * message of the other, which waits for that window's layer; the window has a
 * requester (AmigaWriter does that when it is sized while it draws).  That must
 * hang nobody else: the menu button does nothing there.
 *
 * Then the user drags and sizes windows all the time, sometimes changes his mind
 * with the menu button, and shows menus, some programs answer IDCMP_REQVERIFY and
 * IDCMP_MENUVERIFY late or not at all, and he holds a gadget and the menu button at
 * the same time, and clicks and types in the requesters, while the windows are drawn in,
 * refreshed, moved, sized, arranged, closed and opened, and screens change their
 * places.  The argument is the seed.
 *
 * It fails when a task or input.device waits for ever, when locks are left over,
 * and when something of a frame stays on the screen.
 */
#include "../../probes/intuition/menusess.h"
#include <stdlib.h>

#define ROUNDS 300
#define OWNERS 3
#define GADX   10       /* a gadget in each window */
#define GADY   35
#define TASKS  (OWNERS + 1)
#define REQX   70       /* the program's own requester */
#define REQY   15

static volatile BOOL g_stop;
static volatile int g_running, g_next;
static volatile ULONG g_rounds[TASKS];
static const char *volatile g_at[TASKS];
static struct Window *volatile g_open[OWNERS];
static ULONG g_seed, g_drags;
static volatile LONG g_dragged;         /* windows that a drag moved or sized */
static volatile LONG g_requests;        /* requesters that two presses opened */
static volatile LONG g_downs, g_ups;    /* GADGETDOWN and GADGETUP of gadgets of requesters */
static volatile LONG g_ended;           /* requesters that a gadget ended */
static volatile LONG g_unanswered;
static struct SignalSemaphore g_one;
static volatile LONG g_locked;          /* calls with a layer locked */
static struct Screen *g_t;              /* another screen */
static struct Window *g_w;
static struct Requester g_block;
static struct Task *g_hung[2];
static volatile WORD g_stuck;

static ULONG rnd(ULONG *seed, ULONG n)
{
    *seed = *seed * 1103515245UL + 12345;
    return (*seed >> 16) % n;
}

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
}

static void refresh(struct Window *w)
{
    BeginRefresh(w);
    SetAPen(w->RPort, 2);
    RectFill(w->RPort, 10, 15, 60, 28);
    EndRefresh(w, TRUE);
}

/* what is in a program's requester, one below the other: a button that ends it, a string
 * and a knob */
struct Asks
{
    struct Gadget gad[3];
    struct StringInfo si;
    struct PropInfo pi;
    struct Image knob;
    UBYTE text[20], undo[20];
};

static void ask_init(struct Requester *r, struct Asks *a)
{
    static const UWORD types[] = { GTYP_BOOLGADGET, GTYP_STRGADGET, GTYP_PROPGADGET };
    WORD i;

    memset(a, 0, sizeof(*a));
    a->si.Buffer = a->text;
    a->si.UndoBuffer = a->undo;
    a->si.MaxChars = sizeof(a->text);
    a->pi.Flags = AUTOKNOB | FREEHORIZ;
    a->pi.HorizBody = 0x4000;
    for (i = 0; i < 3; i++) {
        a->gad[i].NextGadget = i < 2 ? &a->gad[i + 1] : NULL;
        a->gad[i].LeftEdge = 4;
        a->gad[i].TopEdge = 2 + 12 * i;
        a->gad[i].Width = 80;
        a->gad[i].Height = 10;
        a->gad[i].Flags = GFLG_GADGHCOMP;
        a->gad[i].Activation = GACT_RELVERIFY | (i < 2 ? GACT_ENDGADGET : GACT_FOLLOWMOUSE);
        if (i == 1)     /* it tells of its use without Return, too */
            a->gad[i].Activation |= GACT_IMMEDIATE;
        a->gad[i].GadgetType = types[i] | GTYP_REQGADGET;
        a->gad[i].GadgetID = 100 + i;
    }
    a->gad[1].SpecialInfo = &a->si;
    a->gad[2].SpecialInfo = &a->pi;
    a->gad[2].GadgetRender = &a->knob;
    InitRequester(r);
    r->LeftEdge = REQX;
    r->TopEdge = REQY;
    r->Width = 90;
    r->Height = 40;
    r->BackFill = 3;
    r->ReqGadget = a->gad;
}

/* returns how often the window was moved or sized, by the user or its program */
static WORD answer(struct Window *w, struct Requester *mine, struct IntuiMessage **late, ULONG *seed)
{
    WORD n = 0;
    struct IntuiMessage *m;
    ULONG class;

    /* what was not answered before */
    if (*late && rnd(seed, 8) == 0) {
        ReplyMsg((struct Message *)*late);
        *late = NULL;
    }
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        class = m->Class;
        if (class == IDCMP_CHANGEWINDOW && m->Code == CWCODE_MOVESIZE)
            n++;
        if (class == IDCMP_GADGETDOWN)
            g_downs++;
        if (class == IDCMP_GADGETUP && ((struct Gadget *)m->IAddress)->GadgetID >= 100) {
            g_ups++;
            if (((struct Gadget *)m->IAddress)->GadgetID < 102 && !(mine->Flags & REQACTIVE))
                g_ended++;
        }
        if (class == IDCMP_SIZEVERIFY)
            Delay(rnd(seed, 6));
        if ((class == IDCMP_REQVERIFY || class == IDCMP_MENUVERIFY) && !*late && rnd(seed, 2)) {
            *late = m;
            g_unanswered++;
            continue;
        }
        ReplyMsg((struct Message *)m);
        if (class == IDCMP_REFRESHWINDOW)
            refresh(w);
    }
    if (w->FirstRequest && w->FirstRequest != mine) {
        g_requests++;
        if (rnd(seed, 2))
            EndRequest(w->FirstRequest, w);
    }
    return n;
}

/* a program with a window */
static BOOL own(int me, ULONG *seed)
{
    struct Window *w;
    struct Requester req, mine;
    struct Asks asks;
    struct Gadget gad;
    struct Window *second;
    struct IntuiMessage *late = NULL;
    WORD told = 0;
    int i, n = 5 + rnd(seed, 20);

    g_at[me] = "OpenWindow";
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, rnd(seed, 300), WA_Top, 20 + rnd(seed, 80),
                       WA_Width, 200, WA_Height, 70, WA_MinWidth, 80, WA_MinHeight, 40, WA_MaxWidth, 500,
                       WA_MaxHeight, 200, WA_Activate, TRUE, WA_DragBar, TRUE, WA_SizeGadget, TRUE,
                       WA_DepthGadget, TRUE, WA_Title, (ULONG)"drag me", rnd(seed, 2) ? WA_SimpleRefresh : WA_SmartRefresh,
                       TRUE, WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEMOVE | IDCMP_MENUPICK | IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW | IDCMP_REFRESHWINDOW |
                       (rnd(seed, 2) ? IDCMP_SIZEVERIFY : 0) | (rnd(seed, 2) ? IDCMP_REQVERIFY : 0) |
                       (rnd(seed, 4) ? 0 : IDCMP_MENUVERIFY), TAG_END);
    if (!w)
        return FALSE;
    SetMenuStrip(w, &g_menu);
    memset(&gad, 0, sizeof(gad));
    gad.LeftEdge = GADX;
    gad.TopEdge = GADY;
    gad.Width = 40;
    gad.Height = 15;
    gad.Flags = GFLG_GADGHCOMP;
    gad.Activation = GACT_RELVERIFY;
    gad.GadgetType = GTYP_BOOLGADGET;
    AddGList(w, &gad, -1, 1, NULL);
    ask_init(&mine, &asks);
    if (rnd(seed, 3) == 0) {    /* for two presses of the menu button */
        InitRequester(&req);
        req.LeftEdge = req.TopEdge = 15;
        req.Width = 50;
        req.Height = 20;
        SetDMRequest(w, &req);
    }
    Forbid();
    g_open[me] = w;
    Permit();
    for (i = 0; i < n; i++) {
        switch (rnd(seed, 17)) {
        case 0: told--; g_at[me] = "MoveWindow"; MoveWindow(w, (WORD)rnd(seed, 21) - 10, (WORD)rnd(seed, 11) - 5); break;
        case 1: told--; g_at[me] = "SizeWindow"; SizeWindow(w, (WORD)rnd(seed, 21) - 10, (WORD)rnd(seed, 11) - 5); break;
        case 2: told--; g_at[me] = "ChangeWindowBox"; ChangeWindowBox(w, rnd(seed, 200), rnd(seed, 90), 220, 80); break;
        case 3: g_at[me] = "WindowToFront"; WindowToFront(w); break;
        case 4: g_at[me] = "WindowToBack"; WindowToBack(w); break;
        case 5: g_at[me] = "SetWindowTitles"; SetWindowTitles(w, (STRPTR)"drag me", (STRPTR)"screen"); break;
        case 6: g_at[me] = "ActivateWindow"; ActivateWindow(w); break;
        case 8:
            g_at[me] = "a requester";
            if (mine.Flags & REQACTIVE)
                EndRequest(&mine, w);
            else
                Request(&mine, w);
            break;
        case 9:
        case 10:
            g_at[me] = "a call with the layer locked";
            /* one at a time: two that have a layer each and want the other's hang */
            ObtainSemaphore(&g_one);
            g_locked++;
            LockLayerRom(w->WLayer);
            if (rnd(seed, 2)) {
                second = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 400, WA_Top, 150, WA_Width, 80,
                                        WA_Height, 40, TAG_END);
                UnlockLayerRom(w->WLayer);
                if (second)
                    CloseWindow(second);
            } else {
                if (mine.Flags & REQACTIVE)
                    EndRequest(&mine, w);
                else
                    Request(&mine, w);
                UnlockLayerRom(w->WLayer);
            }
            ReleaseSemaphore(&g_one);
            break;
        case 7: g_at[me] = "a refresh"; refresh(w); break;
        case 11: g_at[me] = "ActivateGadget"; ActivateGadget(&asks.gad[1], w, &mine); break;
        case 12: g_at[me] = "RefreshGList"; RefreshGList(asks.gad, w, &mine, 3); break;
        default:
            g_at[me] = "RectFill";
            SetAPen(w->RPort, 1 + rnd(seed, 3));
            RectFill(w->RPort, 10, 15, 70, 30);
        }
        g_at[me] = "Delay";
        Delay(rnd(seed, 6));
        told += answer(w, &mine, &late, seed);
    }
    if (told > 0) {
        Forbid();
        g_dragged += told;
        Permit();
    }
    g_at[me] = "EndRequest";
    if (mine.Flags & REQACTIVE)
        EndRequest(&mine, w);
    while (!ClearDMRequest(w))
        EndRequest(&req, w);
    g_at[me] = "CloseWindow";
    Forbid();
    g_open[me] = NULL;
    Permit();
    CloseWindow(w);
    g_at[me] = "";
    return TRUE;
}

/* screens change their places */
static BOOL screens(int me, ULONG *seed)
{
    g_at[me] = "ScreenToFront";
    ScreenToFront(rnd(seed, 4) ? g_s : g_t);
    g_at[me] = "ScreenToBack";
    if (rnd(seed, 4) == 0)
        ScreenToBack(g_t);
    g_at[me] = "";
    Delay(10 + rnd(seed, 20));
    return TRUE;
}

static void worker(void)
{
    int me = g_next;
    ULONG seed = g_seed * 77 + me * 999;

    SetTaskPri(FindTask(NULL), me % 3 - 1);
    g_next = -1;
    while (!g_stop)
        g_rounds[me] += me < OWNERS ? own(me, &seed) : screens(me, &seed);
    Forbid();
    g_running--;
}

/* two that hang */
static void refresher(void)
{
    g_hung[0] = FindTask(NULL);
    BeginRefresh(g_w);
    LockLayer(0, g_w->WLayer);
    g_stuck = 1;
    Wait(SIGBREAKF_CTRL_C);     /* (the other's message) */
    UnlockLayer(g_w->WLayer);
    EndRefresh(g_w, TRUE);
    g_stuck = 3;
}

static void drawer(void)
{
    g_hung[1] = FindTask(NULL);
    g_stuck = 2;
    RectFill(g_w->RPort, 20, 20, 60, 40);
}

static BOOL hang(void)
{
    int i;

    g_t = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_t, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 100,
                         WA_Activate, TRUE, WA_IDCMP, IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS, TAG_END);
    if (!g_t || !g_w)
        return FALSE;
    SetMenuStrip(g_w, &g_menu);
    InitRequester(&g_block);
    Request(&g_block, g_w);
    CreateNewProcTags(NP_Entry, (ULONG)refresher, NP_StackSize, 8192, TAG_END);
    while (g_stuck != 1)
        Delay(1);
    CreateNewProcTags(NP_Entry, (ULONG)drawer, NP_StackSize, 8192, TAG_END);
    while (g_stuck != 2)
        Delay(1);
    down();
    check("no menus of the window with the requester", !(g_w->Flags & WFLG_MENUSTATE));
    up();
    move(300, 100, 0);
    if (!finish_events()) {
        check("input.device goes on", FALSE);
        return FALSE;
    }
    Signal(g_hung[0], SIGBREAKF_CTRL_C);
    for (i = 0; i < 50 && g_stuck != 3; i++)
        Delay(1);
    check("those that hung go on", g_stuck == 3);
    EndRequest(&g_block, g_w);
    CloseWindow(g_w);
    ScreenToBack(g_t);
    return TRUE;
}

/* the user takes a window that is there now; it may be gone or elsewhere when
 * the press arrives */
static void drag(ULONG *seed)
{
    int i = rnd(seed, OWNERS), n;
    BOOL size = rnd(seed, 2), found;
    WORD x = 0, y = 0;

    Forbid();
    found = g_open[i] != NULL;
    if (found) {
        x = g_open[i]->LeftEdge + (size ? g_open[i]->Width - 5 : 30);
        y = g_open[i]->TopEdge + (size ? g_open[i]->Height - 4 : 4);
    }
    Permit();
    if (!found) {
        Delay(2);
        return;
    }
    g_drags++;
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    for (n = rnd(seed, 6); n; n--) {
        Delay(rnd(seed, 3));
        x += (WORD)rnd(seed, 81) - 40;
        y += (WORD)rnd(seed, 41) - 20;
        event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, IEQUALIFIER_LEFTBUTTON, x < 0 ? 0 : x, y < 0 ? 0 : y);
    }
    if (rnd(seed, 4) == 0) {
        event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
        event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    }
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}

static void some_menus(ULONG *seed)
{
    int n;

    for (n = 1 + rnd(seed, 3); n; n--) {        /* no more events than fit (menusess.h) */
        event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
        Delay(1 + rnd(seed, 3));
        event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    }
}

/* both buttons, the select button on a gadget */
static void both(ULONG *seed)
{
    static const UWORD seq[4][4] = {
        { IECODE_LBUTTON, IECODE_RBUTTON, IECODE_LBUTTON | IECODE_UP_PREFIX, IECODE_RBUTTON | IECODE_UP_PREFIX },
        { IECODE_LBUTTON, IECODE_RBUTTON, IECODE_RBUTTON | IECODE_UP_PREFIX, IECODE_LBUTTON | IECODE_UP_PREFIX },
        { IECODE_RBUTTON, IECODE_LBUTTON, IECODE_LBUTTON | IECODE_UP_PREFIX, IECODE_RBUTTON | IECODE_UP_PREFIX },
        { IECODE_RBUTTON, IECODE_LBUTTON, IECODE_RBUTTON | IECODE_UP_PREFIX, IECODE_LBUTTON | IECODE_UP_PREFIX } };
    int i = rnd(seed, OWNERS), k = rnd(seed, 4);
    WORD x = -1, y = 0;

    Forbid();
    if (g_open[i]) {
        x = g_open[i]->LeftEdge + GADX + 10;
        y = g_open[i]->TopEdge + GADY + 5;
    }
    Permit();
    if (x < 0)
        return;
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
    for (i = 0; i < 4; i++) {
        event(IECLASS_RAWMOUSE, seq[k][i], IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        Delay(rnd(seed, 4));
    }
}

/* he uses the requester that a program may have open there */
static void in_requester(ULONG *seed)
{
    int i = rnd(seed, OWNERS), k = rnd(seed, 3), n;
    WORD x = -1, y = 0;

    Forbid();
    if (g_open[i] && g_open[i]->FirstRequest) {
        x = g_open[i]->LeftEdge + REQX + 10 + rnd(seed, 60);
        y = g_open[i]->TopEdge + REQY + 6 + 12 * k;
    }
    Permit();
    if (x < 0)
        return;
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    for (n = rnd(seed, 4); n; n--) {
        Delay(rnd(seed, 4));
        event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, IEQUALIFIER_LEFTBUTTON, x + (WORD)rnd(seed, 21) - 10, y);
    }
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    if (k == 1 && rnd(seed, 2)) {
        event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
        event(IECLASS_RAWKEY, 0x44, 0, 0, 0);
    }
}

/* what the user does above meets a requester or not; here every click does: each gadget
 * tells of its release, and two of them end the requester */
static void clicks(void)
{
    static const char *const names[] = { "the button tells and ends it", "the string tells and ends it", "the knob tells and leaves it" };
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 50, WA_Top, 50, WA_Width, 200, WA_Height, 70,
                                      WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP | IDCMP_REQCLEAR, TAG_END);
    struct Requester r;
    struct Asks asks;
    struct IntuiMessage *m;
    WORD i, up, clear;

    if (!w) {
        check("a window for clicks", FALSE);
        return;
    }
    ScreenToFront(g_s);
    ask_init(&r, &asks);
    for (i = 0; i < 3; i++) {
        up = clear = 0;
        Request(&r, w);
        move(w->LeftEdge + REQX + 20, w->TopEdge + REQY + 6 + 12 * i, 0);
        button(IECODE_LBUTTON);
        button(IECODE_LBUTTON | IECODE_UP_PREFIX);
        if (i == 1)
            event(IECLASS_RAWKEY, 0x44, 0, 0, 0);
        finish_events();
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (m->Class == IDCMP_GADGETUP)
                up += ((struct Gadget *)m->IAddress)->GadgetID == 100 + i;
            else
                clear++;
            ReplyMsg((struct Message *)m);
        }
        check(names[i], up == 1 && clear == (i < 2) && !w->FirstRequest == (i < 2));
        while (w->FirstRequest)
            EndRequest(w->FirstRequest, w);
    }
    CloseWindow(w);
}

/* the screen without windows is as it was, below its title bar */
static BOOL clean(void)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    LONG i, p, from = (LONG)(g_s->BarHeight + 1) * bm->BytesPerRow, n = 0;

    WaitBlit();
    for (p = 0; p < bm->Depth; p++)
        for (i = from; i < (LONG)g_s->Height * bm->BytesPerRow; i++)
            n += bm->Planes[p][i] != 0;
    if (n)
        printf("%ld bytes are not clear\n", n);
    return n == 0;
}

static void where(void)
{
    int i;

    for (i = 0; i < TASKS; i++)
        printf("  task %d: %lu rounds, %s\n", i, (unsigned long)g_rounds[i], g_at[i]);
}

int main(int argc, char **argv)
{
    ULONG seed;
    int i, n;

    seed = g_seed = argc > 1 ? atoi(argv[1]) : 1;
    SetTaskPri(FindTask(NULL), 3);
    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_a = g_b = NULL;
    if (!hang())
        return 20;
    InitSemaphore(&g_one);
    for (i = 0; i < TASKS; i++) {
        g_running++;
        g_at[i] = "";
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, NP_Name, (ULONG)"stress", TAG_END);
        while (g_next != -1)
            Delay(1);
    }
    for (n = 0; n < ROUNDS; n++) {
        if (rnd(&seed, 3) == 0)
            in_requester(&seed);
        else if (rnd(&seed, 5))
            drag(&seed);
        else if (rnd(&seed, 2))
            both(&seed);
        else
            some_menus(&seed);
        if (!finish_events())
            break;
    }
    check("input.device goes on", n == ROUNDS);
    if (n < ROUNDS) {
        where();
        return 20;
    }
    g_stop = TRUE;
    for (i = 0; i < 1500 && g_running; i++)
        Delay(1);
    check("all tasks are done", !g_running);
    if (g_running) {
        where();
        return 20;
    }
    for (i = 0; i < TASKS; i++)
        check("the task did something", g_rounds[i] > 0);
    check("drags moved or sized windows", g_dragged >= 10);
    check("gadgets of requesters were used", g_downs + g_ups > 0);
    clicks();
    check("the layers are free", layers_free());
    check("nothing is left on the screen", clean());
    where();
    printf("drags %lu, with a result %ld, requesters seen %ld, down %ld, up %ld, ended %ld, not answered %ld, locked %ld\n", (unsigned long)g_drags, (long)g_dragged,
           (long)g_requests, (long)g_downs, (long)g_ups, (long)g_ended, (long)g_unanswered, (long)g_locked);

    check("the other screen is closed", CloseScreen(g_t));
    check("the screen is closed", CloseScreen(g_s));
    printf("PASS: the end\n");
    CloseDevice((struct IORequest *)g_req[0]);
    return 0;
}
