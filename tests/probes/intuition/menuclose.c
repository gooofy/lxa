/*
 * Probe: the menu button is pressed while the window is being closed.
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

    g_victim = g_a;
    hold(NULL);
    start(closer);
    Delay(5);
    down();
    unhold();
    Delay(20);
    up();
    result("the window is being closed when the button is pressed");
    g_a = window(20, 60, TRUE);
    Delay(5);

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
