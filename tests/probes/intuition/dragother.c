/*
 * Probe: calls for a window on another screen while the user drags one: are they
 * carried out while the button is held?  (All but Request() and EndRequest() have
 * returned by then on 3.1, on lxa none has: LXA_UNIMPLEMENTED in _frame_over_late().)
 */
#include "dragcalls.h"

static void t_nothing(void) { }
static void t_move(void) { MoveWindow(g_there, 5, 3); }
static void t_size(void) { SizeWindow(g_there, 6, 4); }
static void t_box(void) { ChangeWindowBox(g_there, 30, 50, 180, 70); }
static void t_zip(void) { ZipWindow(g_there); }
static void t_front(void) { WindowToFront(g_there); }
static void t_back(void) { WindowToBack(g_there); }
static void t_infront(void) { MoveWindowInFrontOf(g_there, g_tmp_w); }
static void t_request(void) { InitRequester(&g_rq); g_rq.Width = 40; g_rq.Height = 20; Request(&g_rq, g_there); }
static void t_endrequest(void) { EndRequest(&g_rq, g_there); }

static void there(const char *what)
{
    printf("  %s: %d,%d %dx%d, in front %d, requester %d\n", what, g_there->LeftEdge, g_there->TopEdge, g_there->Width,
           g_there->Height, g_there->WLayer->front == NULL, g_there->FirstRequest != NULL);
}

static void one_there(const char *what, void (*call)(void))
{
    printf("%s\n", what);
    move(g_a->LeftEdge + 40, g_a->TopEdge + 3, 0);
    button(IECODE_LBUTTON);
    move(g_a->LeftEdge + 50, g_a->TopEdge + 8, IEQUALIFIER_LEFTBUTTON);
    start(call);
    Delay(6);
    there("button held");
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("  ends %d", job_ends(50));
    printf(", input goes on %d\n", finish_events());
    Delay(5);
    there("released");
    printf("  the other at %d,%d\n", g_a->LeftEdge, g_a->TopEdge);
    MoveWindow(g_a, 40 - g_a->LeftEdge, 60 - g_a->TopEdge);
    Delay(5);
}

/* the menu button ends the drag while the call waits; nothing arranges screens
 * while it is held (probe intuition/screendepth) */
static void menu_button(const char *what, void (*call)(void))
{
    printf("%s, then the menu button\n", what);
    ScreenToFront(g_s);
    Delay(5);
    move(g_a->LeftEdge + 40, g_a->TopEdge + 3, 0);
    button(IECODE_LBUTTON);
    move(g_a->LeftEdge + 50, g_a->TopEdge + 8, IEQUALIFIER_LEFTBUTTON);
    start(call);
    Delay(6);
    printf("  button held: in front %d, at %d\n", IntuitionBase->FirstScreen == g_s, g_other->TopEdge);
    down();
    Delay(6);
    printf("  menu button held: in front %d, at %d\n", IntuitionBase->FirstScreen == g_s, g_other->TopEdge);
    up();
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("  ends %d", job_ends(50));
    printf(", input goes on %d\n", finish_events());
    Delay(5);
    printf("  released: in front %d, at %d\n", IntuitionBase->FirstScreen == g_s, g_other->TopEdge);
}

static void second_move(void) { MoveScreen(g_other, 0, 15); }
static volatile int g_second;
static void second_task(void) { second_move(); g_second = 1; }
static void two_moves(void)
{
    CreateNewProcTags(NP_Entry, (ULONG)second_task, NP_StackSize, 8192, TAG_END);
    MoveScreen(g_other, 0, 20);
    while (!g_second)
        Delay(1);
}

static void all(void)
{
    g_tmp_w = win(g_other, 100, 30, 200, 80, FALSE);
    ScreenToFront(g_s);
#define THERE(c) one_there(#c, c)
    THERE(t_nothing);
    THERE(t_move);
    THERE(t_size);
    THERE(t_box);
    THERE(t_zip);
    THERE(t_front);
    THERE(t_back);
    THERE(t_infront);
    THERE(t_request);
    THERE(t_endrequest);
    CloseWindow(g_tmp_w);
    menu_button("ScreenToFront", c_front);
    menu_button("ScreenToBack", c_back);
    menu_button("two MoveScreen", two_moves);
    MoveScreen(g_other, 0, -g_other->TopEdge);
}
