/*
 * Which calls wait while the menu button is held in a window without menus, and
 * while a second press could bring a requester of SetDMRequest().
 */
#include "verify.h"

/* one press, DM pending (up), or held without menus */
static void single(const char *what, void (*call)(void), BOOL dm)
{
    int n = 0;

    printf("%s %s:", dm ? "one press, dm" : "held, no menus", what);
    ActivateWindow(g_a);
    Delay(60);
    finish_events();
    heard();
    if (dm)
        SetDMRequest(g_a, init(&g_dm, 0));
    else
        ClearMenuStrip(g_a);
    down();
    if (dm)
        up();
    start(call);
    while (n < 60 && !g_done) {
        Delay(1);
        n++;
    }
    printf(" %s", !g_done ? "waits" : n <= 10 ? "at once" : "after the double click");
    if (!dm)
        up();
    printf(", up %d\n", job_ends(100));
    Delay(60);
    finish_events();
    heard();
    ClearDMRequest(g_a);
    ResetMenuStrip(g_a, &g_menu);
}

int main(void)
{
    if (!begin())
        return 20;
    single("OpenScreen", c_oscreen, TRUE);
    single("CloseScreen", c_cscreen, TRUE);
    single("OpenWindow", c_open, TRUE);
    single("CloseWindow", c_close, TRUE);
    single("Request", c_ask_b, TRUE);
    single("EndRequest", c_end_b, TRUE);
    single("OpenScreen", c_oscreen, FALSE);
    single("CloseScreen", c_cscreen, FALSE);
    single("OpenWindow", c_open, FALSE);
    single("CloseWindow", c_close, FALSE);
    single("Request", c_ask_b, FALSE);
    single("EndRequest", c_end_b, FALSE);
    cleanup();
    return 0;
}
