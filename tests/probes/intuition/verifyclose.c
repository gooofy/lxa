/*
 * CloseWindow() of the window that is asked and does not answer, or in which the
 * user holds the menu button.
 */
#include "verify.h"

static void closing(int q, BOOL release)
{
    printf("%s closes, %s:", questions[q], release || !q ? "let go" : "held");
    ask(q);
    if (release)
        up();
    start(c_closea);
    printf(" back %d", job_ends(130));
    if (!release)
        button(q == 4 ? IECODE_LBUTTON | IECODE_UP_PREFIX : IECODE_RBUTTON | IECODE_UP_PREFIX);
    printf(", up %d", job_ends(100));
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0xa0, 0, 0, 0);
    printf(", input %d\n", finish_events());
    g_a = mk();
    g_dm.Flags = 0;
    clean();
}

static void own(int kind)
{
    int n = 0;
    static const char *const names[] = { "held, no menus", "held, dm", "one press, dm", "dm asked, held", "dm asked, up" };

    printf("own window, %s:", names[kind]);
    ActivateWindow(g_a);
    Delay(60);
    finish_events();
    heard();
    if (kind)
        SetDMRequest(g_a, init(&g_dm, 0));
    else
        ClearMenuStrip(g_a);
    if (kind > 2)
        ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_REQVERIFY);
    down();
    if (kind > 1)
        up();
    if (kind > 2)
        down();
    if (kind > 3)
        up();
    start(c_closea);
    while (n < 60 && !g_done) {
        Delay(1);
        n++;
    }
    printf(" %s", !g_done ? "waits" : n <= 10 ? "at once" : "after the double click");
    if (kind < 2 || kind == 3)
        up();
    printf(" up %d\n", job_ends(100));
    g_a = mk();
    g_dm.Flags = 0;
    clean();
}

int main(void)
{
    if (!begin())
        return 20;
    int i;

    closing(0, FALSE);
    closing(2, FALSE);
    closing(4, FALSE);
    closing(2, TRUE);
    closing(3, TRUE);
    for (i = 0; i < 5; i++)
        own(i);
    cleanup();
    return 0;
}
