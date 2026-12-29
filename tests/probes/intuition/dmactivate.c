/*
 * ActivateWindow() of another window while the menu button is held, or pressed in a
 * window with a requester of SetDMRequest().
 */
#include "verify.h"

static void active(int kind)
{
    int i;
    static const char *const names[] = { "control", "one press dm", "held", "held dm", "pressed twice", "waiting for the answer" };
    struct IntuiMessage *m = NULL;

    printf("ActivateWindow, %s:", names[kind]);
    ActivateWindow(g_a);
    Delay(80);
    finish_events();
    heard();
    if (kind == 5)
        m = ask(2);
    else {
        if (kind == 1 || kind == 3 || kind == 4)
            SetDMRequest(g_a, init(&g_dm, 0));
        if (kind)
            down();
        if (kind == 1 || kind == 4)
            up();
    }
    ActivateWindow(g_b);
    Delay(3);
    printf(" %d", IntuitionBase->ActiveWindow == g_b);
    if (kind == 4) {
        down();
        up();
    }
    for (i = 0; i < 4; i++) {
        Delay(20);
        printf(" %d", IntuitionBase->ActiveWindow == g_b);
    }
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(3);
    if (kind == 2 || kind == 3 || kind == 5)
        up();
    Delay(20);
    printf(" up %d", IntuitionBase->ActiveWindow == g_b);
    move(61, 101, 0);
    Delay(5);
    printf(" move %d", IntuitionBase->ActiveWindow == g_b);
    if (g_dm.Flags & REQACTIVE)
        EndRequest(&g_dm, g_a);
    Delay(20);
    printf(" end %d\n", IntuitionBase->ActiveWindow == g_b);
    heard();
    clean();
}

int main(void)
{
    if (!begin())
        return 20;
    int i;

    for (i = 0; i < 6; i++)
        active(i);
    cleanup();
    return 0;
}
