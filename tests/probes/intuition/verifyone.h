/*
 * verifyone.h - one call while a question is not answered (probes verifywaits, verifyheld)
 */
#include "verify.h"

/* late: the call comes shortly before the time is over */
static void one(const char *what, int q, void (*call)(void), BOOL late)
{
    struct IntuiMessage *m;
    int n = 0;

    printf("%s%s, %s:", questions[q], q ? ", held" : "", what);
    m = ask(q);
    Delay(late ? 130 : 0);
    start(call);
    while (n < 60 && !g_done) {
        Delay(1);
        n++;
    }
    printf(" %s", !g_done ? "waits" : n <= 5 ? "at once" : "when the time is over");
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0xa0, 0, 0, 0);
    Delay(3);
    if (q >= 1 && q <= 3)
        up();
    if (q == 4)
        button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf(", up %d", job_ends(100));
    if (m)
        ReplyMsg((struct Message *)m);
    printf(", answered %d", job_ends(100));
    Delay(5);
    printf(", dm %d, input %d\n", (g_dm.Flags & REQACTIVE) != 0, finish_events());
    if (g_dm.Flags & REQACTIVE)
        EndRequest(&g_dm, g_a);
    if (g_r.Flags & REQACTIVE)
        EndRequest(&g_r, g_r.RWindow);
    heard();
    clean();
}
