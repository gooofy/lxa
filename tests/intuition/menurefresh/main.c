/*
 * Menus and programs that hold one layer while they need another: what a program
 * does between BeginRefresh() and EndRefresh() must not stop input.device for
 * good.  And menus that a handler takes away while they are shown.
 *
 * Not a probe: AmigaOS 3.1 hangs already in the first case (its input.device
 * waits for one window's layer and has the other one's), and also when a window is
 * closed during its own refresh while the menu button is pressed.
 */
#include "../../probes/intuition/menusess.h"
#include <stdlib.h>

static int g_errors;
static struct Window *g_refreshed, *g_drawn_in;
static volatile int g_begun;

static void refresh_and_draw(void)
{
    BeginRefresh(g_refreshed);
    g_begun = 1;
    Delay(20);
    SetAPen(g_drawn_in->RPort, 1);
    RectFill(g_drawn_in->RPort, 20, 20, 40, 40);
    EndRefresh(g_refreshed, TRUE);
}

static void refresh_and_open(void)
{
    struct Window *w;

    BeginRefresh(g_refreshed);
    g_begun = 1;
    Delay(20);
    w = window(100, 150, FALSE);
    CloseWindow(w);
    EndRefresh(g_refreshed, TRUE);
}

static void refresh_and_close(void)
{
    BeginRefresh(g_b);
    g_begun = 1;
    Delay(20);
    CloseWindow(g_b);
}

/* Request() waits while the menu button is held, also in a window without
 * menus, and lends its layer: for all of it, not for the damage alone, which is
 * none here, so that the program itself draws nothing before and after */
static struct Requester g_asked;

static void refresh_and_ask(void)
{
    BeginRefresh(g_refreshed);
    LockLayerRom(g_refreshed->WLayer);
    g_begun = 1;
    Request(&g_asked, g_drawn_in);
    SetAPen(g_refreshed->RPort, 2);
    RectFill(g_refreshed->RPort, 20, 20, 40, 40);
    UnlockLayerRom(g_refreshed->WLayer);
    EndRefresh(g_refreshed, TRUE);
}

static volatile int g_filled;

static void fill(void)
{
    SetAPen(g_refreshed->RPort, 1);
    RectFill(g_refreshed->RPort, 10, 10, 90, 60);
    g_filled = 1;
}

static LONG points(WORD pen)
{
    LONG n = 0;
    WORD x, y;

    for (y = 10; y <= 60; y++)
        for (x = 10; x <= 90; x++)
            n += ReadPixel(&g_s->RastPort, g_refreshed->LeftEdge + x, g_refreshed->TopEdge + y) == pen;
    return n;
}

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        g_errors++;
}

/* everything is done and free again, or the test cannot go on */
static void after(const char *what)
{
    BOOL ok = job_ends(100) && finish_events() && layers_free() && !menus();

    check(what, ok);
    if (!ok)
        exit(20);
}

static void with_menus(const char *what, void (*job)(void))
{
    g_begun = 0;
    start(job);
    while (!g_begun)
        Delay(1);
    down();
    Delay(30);
    up();
    after(what);
}

/* a handler takes the window or its menus away at the next key */
static volatile int g_take;
static struct Window *g_new;

static struct InputEvent *handler(struct InputEvent *list __asm("a0"), APTR data __asm("a1"))
{
    if (list->ie_Class == IECLASS_RAWKEY && g_take) {
        if (g_take == 1)
            ClearMenuStrip(g_a);
        else if (g_take == 2)
            CloseWindow(g_a);
        else
            g_new = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 250, WA_Top, 160, WA_Width, 200,
                                   WA_Height, 80, WA_Activate, FALSE, TAG_END);
        g_take = 0;
    }
    return list;
}

static struct Interrupt g_handler;

static void set_handler(UWORD command)
{
    struct IOStdReq io = *g_req[0];

    io.io_Command = command;
    io.io_Data = (APTR)&g_handler;
    DoIO((struct IORequest *)&io);
}

static void taken(const char *what, int take)
{
    g_take = take;
    down();
    move(20, 4, IEQUALIFIER_RBUTTON);
    check("menus are shown", menus());
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    Delay(5);
    check("the handler was called", !g_take);
    check("layers are free at once", layers_free());
    up();
    g_done = 1;
    if (take == 2)
        g_a = window(20, 60, TRUE);
    after(what);
}

/* its layer was not there when the others were locked */
static void opened(void)
{
    g_take = 3;
    down();
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    Delay(5);
    check("a handler opened a window while menus are shown", g_new && menus());
    up();
    g_done = 1;
    printf("the new layer: %d locks, %d waiting\n", g_new->WLayer->Lock.ss_NestCount,
           g_new->WLayer->Lock.ss_QueueCount);
    check("it is not locked, and no lock too many was given back",
          g_new->WLayer->Lock.ss_NestCount == 0 && g_new->WLayer->Lock.ss_QueueCount == -1);
    CloseWindow(g_new);
    after("that window is closed");
}

int main(void)
{
    if (!setup())
        return 20;

    g_refreshed = g_a;
    g_drawn_in = g_b;
    with_menus("refreshes the front window and draws in the other one", refresh_and_draw);
    g_refreshed = g_b;
    g_drawn_in = g_a;
    with_menus("refreshes the other window and draws in the front one", refresh_and_draw);
    with_menus("opens and closes a window during a refresh", refresh_and_open);
    with_menus("closes a window during its refresh", refresh_and_close);
    g_b = window(300, 60, FALSE);
    start(refresh_and_close);
    after("the same without menus");
    g_b = window(300, 60, FALSE);

    ClearMenuStrip(g_a);
    g_refreshed = g_b;
    g_drawn_in = g_a;
    InitRequester(&g_asked);           /* an empty one: no layers change with it */
    down();
    g_begun = 0;
    start(refresh_and_ask);
    while (!g_begun)
        Delay(1);
    Delay(3);
    CreateNewProcTags(NP_Entry, (ULONG)fill, NP_StackSize, 8192, TAG_END);
    Delay(10);
    check("Request() waits in a refresh", !g_done);
    printf("another task filled %ld points\n", points(1));
    check("another task draws in all of the window meanwhile", g_filled && points(1) == 81L * 51);
    up();
    after("then Request() goes on");
    check("where the program still reaches only the damage", points(2) == 0);
    EndRequest(&g_asked, g_a);
    fill();
    check("until EndRefresh()", points(1) == 81L * 51);
    SetMenuStrip(g_a, &g_menu);

    g_handler.is_Code = (void (*)())handler;
    g_handler.is_Node.ln_Pri = 60;
    g_handler.is_Node.ln_Name = "menurefresh";
    set_handler(IND_ADDHANDLER);
    taken("a handler clears the menu strip", 1);
    SetMenuStrip(g_a, &g_menu);
    taken("a handler closes the window", 2);
    opened();
    set_handler(IND_REMHANDLER);
    down();
    check("menus afterwards", menus());
    up();
    after("the end");
    cleanup();
    return g_errors ? 20 : 0;
}
