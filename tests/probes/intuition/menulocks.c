/*
 * Probe: the menu button while another task holds a layer, and CloseWindow() for the
 * window whose menus are shown.
 */
#include "menusess.h"

static struct Window *volatile g_victim;

static void closer(void) { CloseWindow(g_victim); }

static void result(const char *what)
{
    printf("%s: %s, layers %s, input.device %s\n", what, job_ends(50) ? "done" : "not done",
           layers_free() ? "free" : "held", finish_events() ? "goes on" : "hangs");
}

int main(void)
{
    if (!setup())
        return 20;

    hold(g_b->WLayer);
    down();
    P_LONG("menus while a layer is held", menus());
    unhold();
    Delay(5);
    P_LONG("menus when it is free", menus());
    up();
    P_LONG("menus after the release", menus());
    hold(g_b->WLayer);
    down();
    up();
    unhold();
    Delay(5);
    P_LONG("released while it was held, menus", menus());
    finish_events();
    P_LONG("layers free", layers_free());
    messages();

    down();
    g_victim = g_a;
    start(closer);
    P_LONG("closed while its menus are shown", job_ends(20));
    up();
    result("CloseWindow() while menus are shown");
    g_a = window(20, 60, TRUE);
    Delay(5);
    down();
    P_LONG("menus afterwards", menus());
    up();
    finish_events();
    P_LONG("layers free", layers_free());
    cleanup();
    return 0;
}
