/*
 * Several tasks open windows with an active gadget, on a screen of their own or
 * on the common one, draw, refresh, put up requesters, take gadgets away and
 * close everything again, all the time and with priorities that differ and
 * change.  So each of them deactivates and draws windows, and ends gadgets, that
 * another task is just closing.  One more refreshes a window on one screen and
 * draws on another one meanwhile, one activates the windows and gadgets of the
 * others.  The user types and clicks and, unless there is a second argument,
 * presses the menu button; with "draw" two tasks draw all the time in two more
 * windows.  The first argument is the seed.
 *
 * It fails when a task or input.device waits for ever, when a round takes longer
 * than the third argument says (ticks), when locks are left over,
 * and when a gadget class is called for an object that is gone.
 */
#include "../../probes/intuition/menusess.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <libraries/gadtools.h>
#include <clib/gadtools_protos.h>
#include <inline/gadtools.h>
#include <inline/utility.h>
#include <stdlib.h>

struct Library *UtilityBase, *GadToolsBase;

#define OPENERS 3
#define TASKS   5       /* ... across(), meddle() */

static volatile BOOL g_stop;
static volatile int g_running, g_next;
static volatile ULONG g_rounds[TASKS];
static ULONG g_longest[TASKS];
static const char *volatile g_at[TASKS];
static struct Task *g_task[TASKS];
static ULONG g_seed, g_shown;

static ULONG rnd(ULONG *seed, ULONG n)
{
    *seed = *seed * 1103515245UL + 12345;
    return (*seed >> 16) % n;
}

/* a gadget class that draws in every method and knows whether its object is alive */
#define ALIVE 0x474f4f44UL

static struct IClass *g_class;
static volatile ULONG g_dead, g_calls;

static void draw_in_gadget(struct GadgetInfo *gi)
{
    int i;

    for (i = 0; i < 2; i++) {
        struct RastPort *rp = ObtainGIRPort(gi);

        if (rp) {
            SetAPen(rp, 1 + i);
            RectFill(rp, 20, 20, 60, 30);
            ReleaseGIRPort(rp);
        }
    }
}

static ULONG dispatch(struct IClass *cl __asm("a0"), Object *o __asm("a2"), Msg msg __asm("a1"))
{
    ULONG r = 0;

    if (msg->MethodID == OM_NEW) {
        Object *made = (Object *)CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);

        if (made)
            *(ULONG *)INST_DATA(cl, made) = ALIVE;
        return (ULONG)made;
    }
    if (*(ULONG *)INST_DATA(cl, o) != ALIVE) {
        g_dead++;
        return 0;
    }
    switch (msg->MethodID) {
    case OM_DISPOSE:
        *(ULONG *)INST_DATA(cl, o) = 0;
        break;
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_RENDER:
        r = 1;
        break;
    case GM_GOACTIVE:
        r = GMR_MEACTIVE;
        break;
    case GM_HANDLEINPUT: {
        struct InputEvent *ie = ((struct gpInput *)msg)->gpi_IEvent;

        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == IECODE_LBUTTON)
            return GMR_REUSE;
        if (ie->ie_Class != IECLASS_RAWKEY)
            return GMR_MEACTIVE;
        r = ie->ie_Code == 0x44 ? GMR_NOREUSE | GMR_VERIFY : GMR_MEACTIVE;
        break;
    }
    case GM_GOINACTIVE:
        break;
    default:
        return CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);
    }
    if (msg->MethodID != OM_DISPOSE) {
        g_calls++;
        draw_in_gadget(((struct gpRender *)msg)->gpr_GInfo);
        if (*(ULONG *)INST_DATA(cl, o) != ALIVE)
            g_dead++;       /* while its method was at work */
        return r;
    }
    return CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);
}

static void answer(struct Window *w)
{
    struct IntuiMessage *m;

    while (w->UserPort && (m = (struct IntuiMessage *)GetMsg(w->UserPort)))
        ReplyMsg((struct Message *)m);
}

/* the windows and gadgets that the others may activate */
static struct { struct Window *w; struct Gadget *g; } g_open[OPENERS];

static void publish(int me, struct Window *w, struct Gadget *g)
{
    Forbid();
    g_open[me].w = w;
    g_open[me].g = g;
    Permit();
}

enum { K_PLAIN, K_STRGCLASS, K_OWN, K_GADTOOLS, KINDS };

static BOOL a_round(int me, ULONG *seed)
{
    UBYTE buf[20] = "", undo[20], rbuf[20] = "", rundo[20];
    struct StringInfo si = { buf, undo, 0, sizeof(buf) }, rsi = { rbuf, rundo, 0, sizeof(rbuf) };
    struct Gadget plain = { NULL, 20, 20, 100, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET,
                            NULL, NULL, NULL, 0, (APTR)&si, 1, NULL };
    struct Gadget rgad = { NULL, 5, 5, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET | GTYP_REQGADGET,
                           NULL, NULL, NULL, 0, (APTR)&rsi, 2, NULL };
    struct Gadget *first, *gad, *border, *context = NULL;
    struct Requester req;
    struct Screen *s = g_s;
    struct Window *w;
    APTR vi = NULL;
    int kind = rnd(seed, KINDS);
    BOOL own_screen = rnd(seed, 3) == 0, asks = rnd(seed, 4) == 0;

    g_at[me] = "OpenScreen";
    if (own_screen && !(s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000,
                                           TAG_END)))
        return FALSE;
    g_at[me] = "gadgets";
    first = gad = &plain;
    if (kind == K_STRGCLASS)
        first = gad = (struct Gadget *)NewObject(NULL, (STRPTR)"strgclass", GA_Left, 20, GA_Top, 20, GA_Width, 100,
                                                 GA_Height, 12, STRINGA_TextVal, (ULONG)"hello", STRINGA_MaxChars, 20,
                                                 TAG_END);
    else if (kind == K_OWN)
        first = gad = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 20, GA_Top, 20, GA_Width, 60, GA_Height, 20,
                                                 GA_RelVerify, TRUE, TAG_END);
    else if (kind == K_GADTOOLS) {
        struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
        struct NewGadget ng = { 20, 20, 100, 14, NULL, &topaz, 1, 0, NULL, NULL };

        ng.ng_VisualInfo = vi = GetVisualInfoA(s, NULL);
        gad = CreateContext(&context);
        gad = CreateGadget(STRING_KIND, gad, &ng, GTST_String, (ULONG)"hello", GTST_MaxChars, 20, TAG_END);
        first = context;
    }
    /* one in the border: it is drawn by whoever (de)activates the window */
    border = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 100, GA_Top, 2, GA_Width, 20, GA_Height, 6,
                                        GA_TopBorder, TRUE, TAG_END);
    if (!gad || !border)
        return FALSE;

    g_at[me] = "OpenWindow";
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, rnd(seed, 300), WA_Top, 20 + rnd(seed, 80),
                       WA_Width, 300, WA_Height, 100, WA_Activate, TRUE, WA_Gadgets, (ULONG)first,
                       WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_Title, (ULONG)"stress",
                       WA_ScreenTitle, (ULONG)"stress",
                       WA_IDCMP, IDCMP_MENUPICK | IDCMP_GADGETUP | (rnd(seed, 3) ? 0 : IDCMP_MENUVERIFY),
                       rnd(seed, 2) ? WA_SimpleRefresh : WA_SmartRefresh, TRUE, TAG_END);
    if (w) {
        g_at[me] = "SetMenuStrip";
        SetMenuStrip(w, &g_menu);
        g_at[me] = "AddGList";
        AddGList(w, border, -1, 1, NULL);
        RefreshGList(border, w, NULL, 1);
        publish(me, w, gad);
        g_at[me] = "ActivateGadget";
        if (asks) {
            InitRequester(&req);
            req.LeftEdge = 90;
            req.TopEdge = 30;
            req.Width = 90;
            req.Height = 40;
            req.BackFill = 2;
            req.ReqGadget = &rgad;
            Request(&req, w);
            ActivateGadget(&rgad, w, &req);
        } else if (rnd(seed, 4))
            ActivateGadget(gad, w, NULL);
        g_at[me] = "Delay";
        Delay(rnd(seed, 8));
        g_shown += (w->Flags & WFLG_MENUSTATE) != 0;
        answer(w);
        if (rnd(seed, 2)) {
            g_at[me] = "BeginRefresh";
            BeginRefresh(w);
            Delay(rnd(seed, 3));
            RectFill(w->RPort, 20, 40, 50, 60);
            EndRefresh(w, TRUE);
        }
        if (rnd(seed, 3) == 0) {
            g_at[me] = "ClearMenuStrip";
            ClearMenuStrip(w);
        }
        publish(me, NULL, NULL);
        if (asks && rnd(seed, 2)) {
            g_at[me] = "EndRequest";
            EndRequest(&req, w);
        }
        if (rnd(seed, 2)) {
            g_at[me] = "RemoveGList";
            RemoveGList(w, border, 1);
            DisposeObject((Object *)border);
            border = NULL;
            if (kind == K_OWN && rnd(seed, 2)) {
                RemoveGList(w, gad, 1);
                DisposeObject((Object *)gad);
                gad = NULL;
            }
        }
        if (rnd(seed, 2)) {
            g_at[me] = "a refresh before CloseWindow";
            BeginRefresh(w);
            Delay(rnd(seed, 4));
        }
        g_at[me] = "CloseWindow";
        CloseWindow(w);
    }
    g_at[me] = "DisposeObject";
    if (border)
        DisposeObject((Object *)border);
    if (kind == K_GADTOOLS)
        FreeGadgets(context);
    else if (kind != K_PLAIN && gad)
        DisposeObject((Object *)gad);
    if (vi)
        FreeVisualInfo(vi);
    if (own_screen) {
        g_at[me] = "CloseScreen";
        while (!CloseScreen(s))
            Delay(1);
    }
    g_at[me] = "";
    return w != NULL;
}

/* a window on a screen of its own, refreshed while g_b is drawn in */
static struct Screen *g_t;
static struct Window *g_w;

static BOOL across(int me, ULONG *seed)
{
    g_at[me] = "a refresh";
    BeginRefresh(g_w);
    Delay(rnd(seed, 3));
    RectFill(g_b->RPort, 20, 20, 40, 40);
    EndRefresh(g_w, TRUE);
    answer(g_w);
    g_at[me] = "ActivateWindow";
    if (rnd(seed, 3) == 0)
        ActivateWindow(rnd(seed, 2) ? g_w : g_a);
    g_at[me] = "";
    Delay(rnd(seed, 4));
    return TRUE;
}

/* what one program does with the windows of another: they are open when it is called */
static BOOL meddle(int me, ULONG *seed)
{
    int i = rnd(seed, OPENERS);

    SetTaskPri(g_task[i], (LONG)rnd(seed, 4) - 1);
    if (rnd(seed, 2)) {
        g_at[me] = "ActivateWindow";
        Forbid();
        if (g_open[i].w)
            ActivateWindow(g_open[i].w);
        Permit();
    } else {
        g_at[me] = "ActivateGadget";
        Forbid();
        if (g_open[i].w)
            ActivateGadget(g_open[i].g, g_open[i].w, NULL);
        Permit();
    }
    g_at[me] = "";
    Delay(1 + rnd(seed, 4));
    return TRUE;
}

static ULONG ticks(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return (ULONG)ds.ds_Minute * 3000 + ds.ds_Tick;
}

/* draws in one of the windows that stay, without a pause */
static void drawer(void)
{
    struct RastPort *rp = g_next ? g_b->RPort : g_a->RPort;

    g_next = -1;
    while (!g_stop)
        RectFill(rp, 5, 15, 180, 70);
    Forbid();
    g_running--;
}

static void worker(void)
{
    int me = g_next;
    ULONG seed = g_seed * 77 + me * 999, began;

    g_task[me] = FindTask(NULL);
    SetTaskPri(FindTask(NULL), me % 3 - 1);
    g_next = -1;
    while (!g_stop) {
        began = ticks();
        g_rounds[me] += me == OPENERS ? across(me, &seed) : me > OPENERS ? meddle(me, &seed) : a_round(me, &seed);
        began = ticks() - began;
        if (began > g_longest[me])
            g_longest[me] = began;
    }
    Forbid();
    g_running--;
}

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
}

static void where(void)
{
    int i;

    for (i = 0; i < TASKS; i++)
        printf("  task %d: %lu rounds, the longest %lu ticks, %s\n", i, (unsigned long)g_rounds[i],
               (unsigned long)g_longest[i], g_at[i]);
}

int main(int argc, char **argv)
{
    BOOL nomenu = argc > 2;
    BOOL draw = nomenu && !strcmp(argv[2], "draw");
    ULONG seed, limit = argc > 3 ? atoi(argv[3]) : 0;
    int i, n;

    seed = g_seed = argc > 1 ? atoi(argv[1]) : 1;
    SetTaskPri(FindTask(NULL), 3);
    if (!setup() || !(UtilityBase = OpenLibrary((STRPTR)"utility.library", 37)) ||
        !(GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37)))
        return 20;
    g_class = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, sizeof(ULONG), 0);
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_t = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Top, 150, TAG_END);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_t, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                         WA_SimpleRefresh, TRUE, WA_IDCMP, IDCMP_MENUPICK, TAG_END);
    SetMenuStrip(g_w, &g_menu);
    for (i = 0; i < TASKS; i++) {
        g_running++;
        g_at[i] = "";
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, NP_Name, (ULONG)"stress", TAG_END);
        while (g_next != -1)
            Delay(1);
    }
    for (i = 0; draw && i < 2; i++) {
        g_running++;
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)drawer, NP_StackSize, 8192, NP_Priority, -1, TAG_END);
        while (g_next != -1)
            Delay(1);
    }
    for (n = 0; n < 300; n++) {
        switch (rnd(&seed, nomenu ? 6 : 10)) {
        case 0:
            event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
            break;
        case 1:
            event(IECLASS_RAWKEY, 0x44, 0, 0, 0);
            break;
        case 2:
            event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, rnd(&seed, 640), rnd(&seed, 200));
            break;
        case 3: case 4:
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
            break;
        case 5:
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            break;
        case 6: case 7:
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
            break;
        case 8: case 9:
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            break;
        }
        Delay(rnd(&seed, 4));
        if (g_n >= EVENTS - 2) {
            /* nobody may wait for a release for ever */
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
            if (!finish_events())
                break;
        }
    }
    check("input.device goes on", n == 300 && finish_events());
    if (n < 300) {
        where();
        return 20;
    }
    up();
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    g_stop = TRUE;
    for (i = 0; i < 500 && g_running; i++)
        Delay(1);
    check("all tasks are done", !g_running);
    if (g_running) {
        where();
        return 20;
    }
    for (i = 0; i < TASKS; i++)
        check("the task did something", g_rounds[i] >= 10);
    for (i = 0; limit && i < TASKS; i++)
        check("no round took longer than it may", g_longest[i] <= limit);
    check("gadgets were called", g_calls >= 100);
    check("no class was called for a gadget that is gone", !g_dead);
    check("menus were shown", nomenu || g_shown > 0);
    check("the layers are free", layers_free() && screen_free(g_t));
    CloseWindow(g_w);
    check("the screens are closed", CloseScreen(g_t));
    where();
    printf("menus %lu, calls %lu, dead %lu\n", (unsigned long)g_shown, (unsigned long)g_calls, (unsigned long)g_dead);
    ActivateWindow(g_a);
    Delay(5);
    move(60, 100, 0);
    down();
    check("menus afterwards", menus());
    up();
    finish_events();
    FreeClass(g_class);
    CloseLibrary(GadToolsBase);
    CloseLibrary(UtilityBase);
    cleanup();
    return 0;
}
