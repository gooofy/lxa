/*
 * One task closes a window or takes a gadget away while another one, or
 * input.device's task, is at work with it (the rule at _hold_begin() in
 * lxa_intuition.c).  The argument is the case; the order of the tasks is fixed
 * with priorities.  A case fails when somebody waits for ever, when locks are left
 * over, when a gadget class is called for an object that is gone, or when
 * something stale is left on the screen.
 */
#include "../../probes/intuition/menusess.h"
#include <devices/conunit.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <graphics/regions.h>
#include <inline/utility.h>
#include <stdlib.h>

struct Library *UtilityBase;

#define ALIVE 0x474f4f44UL

static struct IClass *g_class;
static struct Gadget *g_gad;
static struct Gadget *volatile g_removed;       /* no method may be called for it */
static struct Window *g_w;
static struct Screen *g_t;
static volatile BOOL g_dead, g_go, g_fine = TRUE;
static volatile int g_in;               /* a method is at work */
static struct RastPort *g_into;         /* it draws in here as well */
static volatile int g_methods, g_together;      /* at work now; the most of them */
static void (*volatile g_key_job)(void), (*volatile g_end_job)(void);   /* what they do then */
static void (*volatile g_render_job)(void);     /* once */

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        g_fine = FALSE;
}

/* a gadget class that takes its time and draws */
static void work(Object *o, struct IClass *cl, struct GadgetInfo *gi, void (*job)(void))
{
    int i;

    if (++g_methods > g_together)
        g_together = g_methods;
    g_in = 1;
    for (i = 0; i < 40; i++)
        WaitTOF();
    if (g_into) {
        SetAPen(g_into, 1);
        RectFill(g_into, 20, 20, 40, 40);
    } else {
        struct RastPort *rp = ObtainGIRPort(gi);

        if (rp) {
            SetAPen(rp, 1);
            RectFill(rp, 20, 20, 40, 40);
            ReleaseGIRPort(rp);
        }
    }
    if (*(ULONG *)INST_DATA(cl, o) != ALIVE)
        g_dead = TRUE;
    if (job)
        job();
    g_in = 2;
    g_methods--;
}

static ULONG dispatch(struct IClass *cl __asm("a0"), Object *o __asm("a2"), Msg msg __asm("a1"))
{
    if (o == (Object *)g_removed && msg->MethodID != OM_NEW && msg->MethodID != OM_DISPOSE) {
        g_dead = TRUE;
        return 0;
    }
    switch (msg->MethodID) {
    case OM_NEW: {
        Object *made = (Object *)CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);

        if (made)
            *(ULONG *)INST_DATA(cl, made) = ALIVE;
        return (ULONG)made;
    }
    case OM_DISPOSE:
        *(ULONG *)INST_DATA(cl, o) = 0;
        break;
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_RENDER: {
        void (*job)(void) = g_render_job;

        g_render_job = NULL;
        if (job)
            job();
        return 1;
    }
    case GM_GOACTIVE:
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT:
        if (((struct gpInput *)msg)->gpi_IEvent->ie_Class == IECLASS_RAWKEY)
            work(o, cl, ((struct gpInput *)msg)->gpi_GInfo, g_key_job);
        return GMR_MEACTIVE;
    case GM_GOINACTIVE:
        work(o, cl, ((struct gpGoInactive *)msg)->gpgi_GInfo, g_end_job);
        return 0;
    }
    return CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);
}

static struct Gadget *own(void)
{
    return (struct Gadget *)NewObject(g_class, NULL, GA_Left, 20, GA_Top, 20, GA_Width, 60, GA_Height, 20, TAG_END);
}

static struct Window *with(struct Gadget *gad)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 150, WA_Width, 200,
                                      WA_Height, 80, WA_Activate, TRUE, WA_Gadgets, (ULONG)gad, WA_DragBar, TRUE,
                                      WA_IDCMP, IDCMP_GADGETUP, TAG_END);

    Delay(5);
    return w;
}

/* a second task */
static volatile BOOL g_other_done;
static void (*g_other)(void);

static void other_task(void)
{
    g_other();
    g_other_done = TRUE;
}

static void other(void (*job)(void))
{
    g_other = job;
    g_other_done = FALSE;
    CreateNewProcTags(NP_Entry, (ULONG)other_task, NP_StackSize, 16384, NP_Name, (ULONG)"another", NP_Priority, 0,
                      TAG_END);
}

static BOOL other_ends(void)
{
    int i;

    for (i = 0; i < 200 && !g_other_done; i++)
        Delay(1);
    return g_other_done;
}

static void activate_a(void) { ActivateWindow(g_a); }

/* the task that closes: it has begun to refresh the window */
static void close_in_refresh(void)
{
    SetTaskPri(FindTask(NULL), 1);
    BeginRefresh(g_w);
    g_go = TRUE;
    Delay(20);
    CloseWindow(g_w);
}

static void close_it(void)
{
    SetTaskPri(FindTask(NULL), 1);
    CloseWindow(g_w);
}

static BOOL both_end(void)
{
    BOOL a = other_ends(), b = job_ends(200);

    check("the other task goes on", a);
    check("the window is closed", b);
    return a && b;
}

static void begin_close(void (*job)(void))
{
    g_go = FALSE;
    start(job);
    while (job == close_in_refresh && !g_go)
        Delay(1);
}

/* another task deactivates the window with an active strgclass gadget */
static void c_string(void)
{
    int i;

    for (i = 0; i < 5; i++) {
        struct Gadget *gad = (struct Gadget *)NewObject(NULL, (STRPTR)"strgclass", GA_Left, 20, GA_Top, 20, GA_Width,
                                                        100, GA_Height, 12, STRINGA_TextVal, (ULONG)"hello",
                                                        STRINGA_MaxChars, 20, TAG_END);

        g_w = with(gad);
        check("the gadget is active", ActivateGadget(gad, g_w, NULL));
        begin_close(close_in_refresh);
        other(activate_a);
        if (!both_end())
            return;
        DisposeObject((Object *)gad);
    }
}

/* the same with a class that takes its time in GM_GOINACTIVE */
static void c_inactive(void)
{
    g_w = with(g_gad = own());
    ActivateGadget(g_gad, g_w, NULL);
    begin_close(close_in_refresh);
    other(activate_a);
    if (both_end())
        DisposeObject((Object *)g_gad);
}

/* ... and is at work already when CloseWindow() is called */
static void c_working(void)
{
    g_w = with(g_gad = own());
    ActivateGadget(g_gad, g_w, NULL);
    other(activate_a);
    while (!g_in)
        Delay(1);
    begin_close(close_it);
    if (!job_ends(200)) {
        check("the window is closed", FALSE);
        return;
    }
    check("not before the method returned", g_in == 2);
    DisposeObject((Object *)g_gad);
    both_end();
}

/* the same with RemoveGList() */
static void c_remove(void)
{
    g_w = with(g_gad = own());
    ActivateGadget(g_gad, g_w, NULL);
    other(activate_a);
    while (!g_in)
        Delay(1);
    RemoveGList(g_w, g_gad, 1);
    check("not before the method returned", g_in == 2);
    DisposeObject((Object *)g_gad);
    check("the other task goes on", other_ends());
    CloseWindow(g_w);
}

/* GM_HANDLEINPUT draws in the window that is being refreshed and closed */
static void c_input(void)
{
    g_w = with(g_gad = own());
    ActivateGadget(g_gad, g_w, NULL);
    begin_close(close_in_refresh);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    check("the window is closed", job_ends(200));
    if (g_done)
        DisposeObject((Object *)g_gad);
}

/* ... or in another one that the closing task has locked */
static void close_with_b(void)
{
    LockLayer(0, g_b->WLayer);
    LockLayer(0, g_b->WLayer);
    g_go = TRUE;
    Delay(20);
    CloseWindow(g_w);
    check("the other layer is still locked", g_b->WLayer->Lock.ss_Owner == FindTask(NULL) &&
                                             g_b->WLayer->Lock.ss_NestCount == 2);
    UnlockLayer(g_b->WLayer);
    UnlockLayer(g_b->WLayer);
}

static void c_lend(void)
{
    g_into = g_b->RPort;
    g_w = with(g_gad = own());
    ActivateGadget(g_gad, g_w, NULL);
    g_go = FALSE;
    start(close_with_b);
    while (!g_go)
        Delay(1);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    check("the window is closed", job_ends(200));
    if (g_done)
        DisposeObject((Object *)g_gad);
}

/* Two methods of the active gadget, one in input.device's task and one in a
 * program's, and each of them takes another gadget away, or closes the window: the
 * second one begins when the first one has returned (AmigaOS 3.1) */
static struct Gadget *g_extra[2];

static void again(struct Gadget *gad)
{
    RemoveGList(g_w, gad, 1);
    AddGList(g_w, gad, -1, 1, NULL);
}
static void again_0(void) { again(g_extra[0]); }
static void again_1(void) { again(g_extra[1]); }
static void close_w(void) { CloseWindow(g_w); }

static void two_methods(void (*job)(void))
{
    int i;

    g_gad = own();
    for (i = 0; i < 2; i++) {
        g_extra[i] = own();
        g_extra[i]->LeftEdge = 90 + i * 50;
    }
    g_gad->NextGadget = g_extra[0];
    g_extra[0]->NextGadget = g_extra[1];
    g_w = with(g_gad);
    ActivateGadget(g_gad, g_w, NULL);
    g_key_job = again_0;
    g_end_job = job;
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    while (!g_in)
        Delay(1);
    other(activate_a);
    check("the other task goes on", other_ends());
    check("both methods returned", !g_methods);
    check("one after the other", g_together == 1);
}

static void c_methods(void)
{
    two_methods(again_1);
    if (!g_methods)
        CloseWindow(g_w);
}

static void c_methods_close(void) { two_methods(close_w); }

/* the user holds a gadget and lets go while its window is refreshed and closed */
static void c_held(void)
{
    static struct Gadget gad = { NULL, 20, 20, 60, 20, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, NULL, NULL,
                                 NULL, 0, NULL, 1, NULL };

    g_w = with(&gad);
    move(50, 180, 0);
    button(IECODE_LBUTTON);
    begin_close(close_in_refresh);
    Delay(30);
    check("the window stays while the button is down", !g_done);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    check("the window is closed", job_ends(200));
}

/* ActivateGadget() by another task */
static struct Gadget *g_second;
static void activate_second(void) { ActivateGadget(g_second, g_w, NULL); }

static void c_activate(void)
{
    g_gad = own();
    g_second = own();
    g_gad->NextGadget = g_second;
    g_second->LeftEdge = 100;
    g_w = with(g_gad);
    ActivateGadget(g_gad, g_w, NULL);
    begin_close(close_in_refresh);
    other(activate_second);
    if (both_end()) {
        DisposeObject((Object *)g_gad);
        DisposeObject((Object *)g_second);
    }
}

/* ... for a gadget that is removed, and its memory used again, while the call waits
 * for the method of the active one: it returns FALSE (AmigaOS 3.1) */
static volatile LONG g_activated;
static void activate_removed(void) { g_activated = ActivateGadget(g_second, g_w, NULL); }

static void remove_second(void)
{
    g_gad = own();
    g_gad->NextGadget = g_second;
    g_w = with(g_gad);
    ActivateGadget(g_gad, g_w, NULL);
    Delay(3);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    while (!g_in)
        Delay(1);
    g_activated = -1;
    other(activate_removed);
    Delay(3);
    RemoveGList(g_w, g_second, 1);
}

static void removed_ends(void)
{
    int i;

    check("the other task goes on", other_ends());
    check("ActivateGadget() failed", !g_activated);
    for (i = 0; i < 4; i++)
        event(IECLASS_RAWKEY, 0x20 + i, 0, 0, 0);
    finish_events();
    CloseWindow(g_w);
}

static void c_dead(void)
{
    struct Gadget *gad = g_second = own();

    gad->LeftEdge = 100;
    remove_second();
    g_removed = gad;
    removed_ends();
    check("it is not active", !(gad->Activation & GACT_ACTIVEGADGET));
    g_removed = NULL;
    DisposeObject((Object *)gad);
}

static void c_dead_reused(void)
{
    static APTR junk[40];
    int i;

    g_second = own();
    g_second->LeftEdge = 100;
    remove_second();
    DisposeObject((Object *)g_second);
    for (i = 0; i < 40; i++)
        if ((junk[i] = AllocMem(60 + i * 2, MEMF_PUBLIC)))
            memset(junk[i], 0x55, 60 + i * 2);
    removed_ends();
    for (i = 0; i < 40; i++)
        if (junk[i])
            FreeMem(junk[i], 60 + i * 2);
}

static void c_dead_string(void)
{
    static UBYTE buf[20], undo[20];
    static struct StringInfo si = { buf, undo, 0, 20 };
    static struct Gadget gad = { NULL, 100, 20, 80, 10, 0, 0, GTYP_STRGADGET, NULL, NULL, NULL, 0, (APTR)&si, 1, NULL };

    g_second = &gad;
    remove_second();
    removed_ends();
    check("nothing is typed into it", !buf[0]);
    check("it is not active", !(gad.Activation & GACT_ACTIVEGADGET) && !(gad.Flags & GFLG_SELECTED));
}

/* another task moves a window of the screen: that waits for every layer */
static void move_b(void) { MoveWindow(g_b, 5, 5); }

static void c_arrange(void)
{
    g_w = with(NULL);
    begin_close(close_in_refresh);
    other(move_b);
    both_end();
}

/* a window that is alone on its screen is deactivated while it is being closed */
static void c_title(void)
{
    g_t = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Top, 150,
                         SA_Title, (ULONG)"Default", TAG_END);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_t, WA_Left, 10, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                         WA_Activate, TRUE, WA_ScreenTitle, (ULONG)"Of the window", TAG_END);
    Delay(5);
    begin_close(close_in_refresh);
    other(activate_a);
    if (!both_end())
        return;
    check("the screen has its own title again", !strcmp((char *)g_t->Title, "Default"));
    CloseScreen(g_t);
}

/* a screen is closed while the user holds its depth gadget */
static void c_depth(void)
{
    g_t = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    {
        struct Screen *s = g_s;

        g_s = g_t;
        move(630, 5, 0);
        button(IECODE_LBUTTON);
        g_s = s;
    }
    check("the screen is closed", CloseScreen(g_t));
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
}

/* a string gadget of a requester ends: drawn where it is */
static UBYTE g_before[200 * 80], g_after[200 * 80];

static void snap(UBYTE *p)
{
    int x, y;

    Delay(5);
    for (y = 0; y < 80; y++)
        for (x = 0; x < 200; x++)
            *p++ = ReadPixel(&g_s->RastPort, g_a->LeftEdge + x, g_a->TopEdge + y);
}

/* pixels that differ outside of the gadget, or anywhere */
static int differ(BOOL outside)
{
    int x, y, n = 0;

    for (y = 0; y < 80; y++)
        for (x = 0; x < 200; x++)
            if (g_before[y * 200 + x] != g_after[y * 200 + x] &&
                !(outside && x >= 100 && x < 160 && y >= 40 && y < 52))
                n++;
    return n;
}

static void c_requester(void)
{
    static UBYTE buf[40];
    static struct StringInfo si = { buf, NULL, 0, 40 };
    static struct Gadget gad = { NULL, 10, 10, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET | GTYP_REQGADGET,
                                 NULL, NULL, NULL, 0, (APTR)&si, 1, NULL };
    static struct Requester req;
    int how;

    for (how = 0; how < 3; how++) {
        strcpy((char *)buf, "abc");
        InitRequester(&req);
        req.LeftEdge = 90;
        req.TopEdge = 30;
        req.Width = 90;
        req.Height = 40;
        req.BackFill = 2;
        req.ReqGadget = &gad;
        ActivateWindow(g_a);
        Request(&req, g_a);
        snap(g_before);
        ActivateGadget(&gad, g_a, &req);
        if (how == 0) {
            down();
            up();
            snap(g_after);
            check("after the menu button all is as before", !differ(FALSE));
        } else if (how == 1) {
            button(IECODE_LBUTTON);
            button(IECODE_LBUTTON | IECODE_UP_PREFIX);
            snap(g_after);
            check("after a click elsewhere, too", !differ(FALSE));
        } else {
            event(IECLASS_RAWKEY, 0x35, 0, 0, 0);
            snap(g_after);
            check("a typed character is in the gadget", differ(FALSE) && !differ(TRUE));
        }
        EndRequest(&req, g_a);
        Delay(5);
    }
}

/* keys typed ahead into a console window cost nothing, also after a refresh */
static ULONG counted(void)
{
    struct DateStamp now;
    volatile ULONG n = 0;
    LONG end;
    int i;

    Delay(1);
    DateStamp(&now);
    end = now.ds_Minute * 3000 + now.ds_Tick + 50;
    do {
        for (i = 0; i < 50; i++)
            n++;
        DateStamp(&now);
    } while (now.ds_Minute * 3000 + now.ds_Tick < end);
    return n;
}

static void c_console(void)
{
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(*io));
    struct Window *w;
    ULONG before, after;
    int i;

    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 150, WA_Width, 300, WA_Height, 80,
                         WA_Activate, TRUE, WA_SimpleRefresh, TRUE, WA_IDCMP, 0, TAG_END);
    io->io_Data = g_w;
    io->io_Length = sizeof(*g_w);
    check("the console opens", !OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0));
    for (i = 0; i < 2000; i++) {
        event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
        if (g_n == EVENTS)
            finish_events();
    }
    finish_events();
    before = counted();
    w = window(60, 140, FALSE);
    Delay(5);
    CloseWindow(w);
    Delay(20);
    after = counted();
    printf("%lu, after a refresh %lu\n", (unsigned long)before, (unsigned long)after);
    check("the machine is as fast as before", after > before - before / 20);
    CloseDevice((struct IORequest *)io);
    CloseWindow(g_w);
}

/* The program has a clip region in the window's layer.  While Intuition draws a
 * gadget without it the class (or, when its layer is lent, another task) changes
 * the layer: afterwards the region is as the program wants it, and all that it
 * draws arrives, also where the window is covered. */
static struct Region *g_region, *volatile g_taken;
static struct Gadget *g_plain;

#define PLACE_X 30
#define PLACE_Y 20
#define PLACE_W 120
#define PLACE_H 45

static void take_region(void) { g_taken = InstallClipRegion(g_w->RPort->Layer, NULL); }

static struct Window *g_busy;           /* its gadget is at work in input.device's task */
static void wait_for_busy(void)
{
    RemoveGList(g_busy, g_extra[0], 1);
    CloseWindow(g_busy);
    DisposeObject((Object *)g_extra[0]);
}

static void begin_busy(void)
{
    g_extra[0] = own();
    g_busy = with(g_extra[0]);
    ActivateGadget(g_extra[0], g_busy, NULL);
    g_in = 0;
    g_into = g_b->RPort;
    g_key_job = take_region;
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    while (!g_in)
        Delay(1);
}

static LONG drawn_in(UBYTE pen)
{
    LONG n = 0;
    int x, y;

    for (y = 0; y < g_w->Height; y++)
        for (x = 0; x < g_w->Width; x++)
            n += ReadPixel(&g_s->RastPort, g_w->LeftEdge + x, g_w->TopEdge + y) == pen;
    return n;
}

static void fill_w(UBYTE pen)
{
    SetAPen(g_w->RPort, pen);
    RectFill(g_w->RPort, 0, 0, g_w->Width - 1, g_w->Height - 1);
}

static void j_nothing(void) { }
static void j_nested(void) { RefreshGList(g_plain, g_w, NULL, 1); }
static void j_move(void) { MoveWindow(g_w, 5, 0); }
static void j_end(void) { EndRefresh(g_w, TRUE); }
static void j_again(void) { EndRefresh(g_w, FALSE); BeginRefresh(g_w); }
static void j_sort(void) { SortLayerCR(g_w->RPort->Layer, -1, -1); }
static void j_region(void) { InstallClipRegion(g_w->RPort->Layer, NewRegion()); }      /* (one region is lost) */

static void in_render(const char *what, void (*job)(void), BOOL refresh)
{
    struct Rectangle place = { PLACE_X, PLACE_Y, PLACE_X + PLACE_W - 1, PLACE_Y + PLACE_H - 1 };
    struct Window *cover;
    struct Layer *layer;

    printf("%s%s\n", what, refresh ? ", in a refresh" : "");
    g_gad = own();
    g_plain = own();
    g_gad->NextGadget = g_plain;
    g_plain->LeftEdge = 90;
    g_w = with(g_gad);
    layer = g_w->RPort->Layer;
    fill_w(1);
    g_region = NewRegion();
    OrRectRegion(g_region, &place);
    InstallClipRegion(layer, g_region);
    cover = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 80, WA_Top, 160, WA_Width, 60, WA_Height, 40,
                           WA_Borderless, TRUE, WA_Activate, FALSE, TAG_END);
    if (job == wait_for_busy)
        begin_busy();
    if (refresh) {
        struct Rectangle part = { 0, 0, 99, 79 };

        LockLayer(0, layer);
        OrRectRegion(layer->DamageList, &part);
        UnlockLayer(layer);
        BeginRefresh(g_w);
    }
    g_render_job = job;
    RefreshGList(g_gad, g_w, NULL, 1);
    check("the class did it", !g_render_job);
    if (job == wait_for_busy) {
        check("the region was in the layer when it was taken out", g_taken == g_region);
        check("it stays out", !layer->ClipRegion);
        InstallClipRegion(layer, g_region);
    } else
        check("the region is in the layer", layer->ClipRegion == g_region);
    if (refresh && job != j_end)
        EndRefresh(g_w, TRUE);
    fill_w(2);
    CloseWindow(cover);
    Delay(5);
    check("the program draws in all of its region", drawn_in(2) == (LONG)PLACE_W * PLACE_H);
    InstallClipRegion(layer, NULL);
    fill_w(3);
    check("and without it in all of the window", drawn_in(3) == (LONG)g_w->Width * g_w->Height);
    DisposeRegion(g_region);
    CloseWindow(g_w);
    DisposeObject((Object *)g_gad);
    DisposeObject((Object *)g_plain);
}

static void c_clip(void)
{
    static const struct { const char *what; void (*job)(void); WORD refresh; } jobs[] = {
        { "nothing", j_nothing, 2 }, { "a nested gadget", j_nested, 2 }, { "the window moves", j_move, 1 },
        { "the refresh ends", j_end, 3 }, { "it begins again", j_again, 3 }, { "sorted", j_sort, 2 },
        { "another region", j_region, 2 },
    };
    unsigned i;

    for (i = 0; i < sizeof(jobs) / sizeof(jobs[0]); i++) {
        if (jobs[i].refresh != 3)
            in_render(jobs[i].what, jobs[i].job, FALSE);
        if (jobs[i].refresh != 1)
            in_render(jobs[i].what, jobs[i].job, TRUE);
    }
}

/* input.device's task, in a method of another window's gadget, waits for the layer */
static void c_clip_lend(void)
{
    in_render("lent", wait_for_busy, FALSE);
    in_render("lent", wait_for_busy, TRUE);
}

/* A class changes rp_Layer of the RastPort that it has from ObtainGIRPort(): the
 * gadget's layer is free all the same afterwards and has the program's region.  On
 * AmigaOS 3.1 it stays locked and the region is lost. */
static void girport(const char *what, struct Layer *(*other)(void))
{
    struct Rectangle place = { PLACE_X, PLACE_Y, PLACE_X + PLACE_W - 1, PLACE_Y + PLACE_H - 1 };
    struct GadgetInfo gi;
    struct RastPort *rp;
    struct Layer *layer;
    ULONG rest;

    puts(what);
    g_gad = own();
    g_w = with(g_gad);
    layer = g_w->RPort->Layer;
    fill_w(1);
    g_region = NewRegion();
    OrRectRegion(g_region, &place);
    InstallClipRegion(layer, g_region);
    rest = layer->reserved1;
    memset(&gi, 0, sizeof(gi));
    gi.gi_Screen = g_s;
    gi.gi_Window = g_w;
    gi.gi_RastPort = g_w->RPort;
    gi.gi_Layer = layer;
    rp = ObtainGIRPort(&gi);
    check("a RastPort", rp != NULL);
    if (rp) {
        rp->Layer = other();
        ReleaseGIRPort(rp);
    }
    check("the layer is free", layer->Lock.ss_NestCount == 0);
    check("it points to nothing of Intuition's", layer->reserved1 == rest);
    check("the region is in the layer", layer->ClipRegion == g_region);
    fill_w(2);
    check("the program draws in all of its region", drawn_in(2) == (LONG)PLACE_W * PLACE_H);
    InstallClipRegion(layer, NULL);
    DisposeRegion(g_region);
    CloseWindow(g_w);
    DisposeObject((Object *)g_gad);
}

static struct Layer *no_layer(void) { return NULL; }
static struct Layer *layer_of_b(void) { return g_b->RPort->Layer; }

static void c_clip_girport(void)
{
    girport("rp_Layer is NULL", no_layer);
    girport("rp_Layer is another window's", layer_of_b);
}

/*
 * A screen that is opened with the Font of another one, which then closes.  On
 * AmigaOS 3.1 Screen.Font still points into the screen that is gone, and Intuition
 * takes the height of titles from there; on lxa nothing reads freed memory.
 */
static void c_screen_font(void)
{
    struct NewScreen ns = { 0, 0, 640, 64, 2, 0, 1, HIRES, CUSTOMSCREEN | SCREENBEHIND };
    struct NewWindow nw = { 0, 20, 200, 40, 0, 1, 0, WFLG_DRAGBAR, NULL, NULL, (UBYTE *)"W",
                            NULL, NULL, 0, 0, 0, 0, CUSTOMSCREEN };
    struct Screen *first = OpenScreen(&ns), *second, *third;
    struct Window *w;
    UBYTE *gone;
    ULONG size = sizeof(struct Screen) + 256;
    WORD top;

    ns.Font = first->Font;
    second = OpenScreen(&ns);
    ns.Font = second->Font;
    third = OpenScreen(&ns);
    nw.Screen = third;
    w = OpenWindow(&nw);
    top = w->BorderTop;
    CloseWindow(w);
    gone = (UBYTE *)first;
    CloseScreen(first);
    CloseScreen(second);
    Forbid();
    while (size && !(first = AllocAbs(size, gone)))     /* what the freed screen was in */
        size -= 8;
    if (first)
        memset(first, 0x33, size);
    Permit();
    check("the freed screen's memory is overwritten", size > sizeof(struct Screen));
    check("the font's name is right", !strcmp((char *)third->Font->ta_Name, "topaz.font"));
    check("the font's height is right", third->Font->ta_YSize == 8);
    w = OpenWindow(&nw);
    check("a window's title bar is as high as before", w && w->BorderTop == top);
    if (w)
        CloseWindow(w);
    CloseScreen(third);
    if (first)
        FreeMem(first, size);
}

static struct { const char *name; void (*run)(void); } g_cases[] = {
    { "string", c_string }, { "inactive", c_inactive }, { "working", c_working }, { "remove", c_remove },
    { "input", c_input }, { "lend", c_lend }, { "held", c_held }, { "activate", c_activate },
    { "arrange", c_arrange }, { "title", c_title }, { "depth", c_depth }, { "requester", c_requester },
    { "console", c_console }, { "methods", c_methods }, { "methods_close", c_methods_close },
    { "dead", c_dead }, { "dead_reused", c_dead_reused }, { "dead_string", c_dead_string },
    { "clip", c_clip }, { "clip_lend", c_clip_lend },
    { "clip_girport", c_clip_girport }, { "screen_font", c_screen_font },
};

int main(int argc, char **argv)
{
    unsigned i;

    SetTaskPri(FindTask(NULL), 2);
    if (argc < 2 || !setup() || !(UtilityBase = OpenLibrary((STRPTR)"utility.library", 37)))
        return 20;
    g_class = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, sizeof(ULONG), 0);
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    for (i = 0; i < sizeof(g_cases) / sizeof(g_cases[0]); i++)
        if (!strcmp(argv[1], g_cases[i].name))
            break;
    if (i == sizeof(g_cases) / sizeof(g_cases[0]))
        return 20;
    g_cases[i].run();
    check("no class was called for a gadget that is gone", !g_dead);
    check("input.device goes on", finish_events());
    check("the layers are free", layers_free());
    if (!g_fine)
        return 20;              /* somebody hangs: nothing can be closed */
    FreeClass(g_class);
    CloseLibrary(UtilityBase);
    cleanup();
    puts("PASS: the end");
    return 0;
}
