/*
 * Probe: a click on a window that is being closed.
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
    struct Window *w;

    if (!setup())
        return 20;

    g_victim = g_b;
    move(400, 110, 0);
    hold(g_a->WLayer);
    start(closer);
    Delay(5);
    button(IECODE_LBUTTON);
    unhold();
    Delay(20);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    result("a click on a window that is being closed");
    P_LONG("ActiveWindow is the closed one", IntuitionBase->ActiveWindow == g_victim);
    w = window(20, 150, FALSE);
    P_LONG("a new one's parent is the closed one", w->Parent == g_victim);
    CloseWindow(w);
    g_b = window(300, 60, FALSE);
    cleanup();
    return 0;
}
