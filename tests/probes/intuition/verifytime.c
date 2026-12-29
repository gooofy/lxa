/*
 * How long intuition waits for the answer to IDCMP_REQVERIFY, IDCMP_MENUVERIFY and
 * IDCMP_SIZEVERIFY, and what is heard then.  Request() of another window tells: it
 * waits as long.
 */
#include "verify.h"

static struct Window *volatile g_child;
static struct Requester g_cr;

/* opens a window, is asked, and ends */
static void child(void)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 160, WA_Width, 200, WA_Height, 60,
                                      WA_Activate, TRUE, WA_IDCMP, IDCMP_REQVERIFY, TAG_END);

    SetDMRequest(w, init(&g_cr, 0));
    g_child = w;
    WaitPort(w->UserPort);
}

static LONG frames(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return ds.ds_Minute * 3000 + ds.ds_Tick;
}

/* when does the question end by itself?  a call that waits tells */
static void when(int q, BOOL release)
{
    struct IntuiMessage *m;
    LONG t;

    printf("%s, %s:", questions[q], release && q > 1 ? "let go" : q ? "held" : "up");
    m = ask(q);
    t = frames();
    if (release) {
        if (q == 4)
            button(IECODE_LBUTTON | IECODE_UP_PREFIX);
        else
            up();
        Delay(3);
        printf(" heard\n");
        heard();
    }
    start(c_ask_b);
    if (!job_ends(300))
        printf(" never\n");
    else {
        t = frames() - t;
        printf(" ends %s\n", t < 30 ? "at once" : t < 170 ? "early" : t <= 200 ? "after 32 ticks" : "late");
    }
    Delay(4);
    heard();
    finish_events();
    EndRequest(&g_r, g_b);
    if (!release) {
        if (q == 4)
            button(IECODE_LBUTTON | IECODE_UP_PREFIX);
        else
            up();
        finish_events();
        printf(" up\n");
        heard();
    }
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    printf(" size %d dm %d\n", g_a->Width, (g_dm.Flags & REQACTIVE) != 0);
    clean();
}

/* buttons and keys do not end it earlier, nor longer */
static void pressed(void)
{
    struct IntuiMessage *m;
    LONG t;

    printf("REQVERIFY, buttons meanwhile:");
    m = ask(0);
    t = frames();
    down();
    up();
    move(g_b->LeftEdge + 60, g_b->TopEdge + 4, 0);
    button(IECODE_LBUTTON);
    move(g_b->LeftEdge + 90, g_b->TopEdge + 20, 0);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0xa0, 0, 0, 0);
    printf(" input %d", finish_events());
    start(c_ask_b);
    job_ends(300);
    t = frames() - t;
    printf(", ends %s\n", t < 170 ? "early" : t <= 200 ? "after 32 ticks" : "late");
    heard();
    printf(" other window at %d,%d, active %d\n", g_b->LeftEdge, g_b->TopEdge, IntuitionBase->ActiveWindow == g_b);
    EndRequest(&g_r, g_b);
    if (m)
        ReplyMsg((struct Message *)m);
    clean();
}

int main(void)
{
    if (!begin())
        return 20;
    when(0, FALSE);
    when(1, FALSE);
    when(2, FALSE);
    when(4, FALSE);
    when(2, TRUE);
    when(3, TRUE);
    when(4, TRUE);

    pressed();

    printf("a window without its task\n");
    CreateNewProcTags(NP_Entry, (ULONG)child, NP_Priority, 1, TAG_END);
    while (!g_child)
        Delay(2);
    Delay(60);
    down();
    up();
    down();
    up();
    Delay(200);
    ActivateWindow(g_a);
    Delay(5);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0xa0, 0, 0, 0);
    printf("  input %d\n", finish_events());
    heard();
    printf("  dm %d\n", (g_cr.Flags & REQACTIVE) != 0);
    cleanup();
    return 0;
}
