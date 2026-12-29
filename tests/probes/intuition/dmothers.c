/*
 * What other windows with IDCMP_MENUVERIFY hear when the active one has a requester
 * of SetDMRequest(): nothing before the time of a double click is over.
 */
#include "verify.h"

static void others(int kind)
{
    struct IntuiMessage *m;
    static const char *const names[] = { "one short press", "held", "two presses", "closed after one", "closed when asked" };

    printf("MENUWAITING, %s\n", names[kind]);
    ActivateWindow(g_a);
    Delay(60);
    finish_events();
    heard();
    ModifyIDCMP(g_b, IDCMP_MENUVERIFY | IDCMP_MOUSEBUTTONS);
    SetDMRequest(g_a, init(&g_dm, 0));
    if (kind == 4)
        ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_REQVERIFY);
    down();
    if (kind != 1)
        up();
    Delay(3);
    if (kind == 2 || kind == 4) {
        down();
        up();
        Delay(3);
    }
    if (kind >= 3) {
        CloseWindow(g_a);
        g_a = NULL;
    }
    Delay(80);
    while ((m = (struct IntuiMessage *)GetMsg(g_b->UserPort))) {
        printf("  b hears %lx %x\n", m->Class, m->Code);
        ReplyMsg((struct Message *)m);
    }
    if (kind == 1) {
        Delay(5);
        up();
        Delay(5);
    }
    while ((m = (struct IntuiMessage *)GetMsg(g_b->UserPort))) {
        printf("  b hears %lx %x\n", m->Class, m->Code);
        ReplyMsg((struct Message *)m);
    }
    if (!g_a)
        g_a = mk();
    else if (g_dm.Flags & REQACTIVE)
        EndRequest(&g_dm, g_a);
    g_dm.Flags = 0;
    heard();
    clean();
}

int main(void)
{
    if (!begin())
        return 20;
    int i;

    for (i = 0; i < 5; i++)
        others(i);
    cleanup();
    return 0;
}
