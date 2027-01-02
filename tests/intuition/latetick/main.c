/*
 * A timer event of input.device waits while a call changes a window (probe
 * intuition/ticklock).  On lxa nothing else may wait for that: keys reach their
 * window while another task's CloseWindow() waits for a layer, and two tasks that
 * are always in such a call, one or the other, do not stop the timer events; nor do
 * two that always have LockIBase().  Who ends in a call or with the lock holds them
 * up for 31 intervals at most.  And a question of Intuition's that a timer event
 * ends (IDCMP_SIZEVERIFY without an answer) ends also while somebody has the lock.
 * AmigaOS 3.1 does not do the first two: its input.device waits there, and moves the
 * windows itself.
 *
 * With an argument: only the question.
 */
#include "../../probes/tickprobe.h"
#include <graphics/layers.h>
#include <dos/dostags.h>
#include <clib/layers_protos.h>
#include <inline/layers.h>
#include <stdio.h>

struct Library *LayersBase;

static int failed;
static volatile BOOL stop;
static volatile WORD running, calls;
static struct Window *other;

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        failed++;
}

static struct Window *open_other(void)
{
    return OpenWindowTags(NULL, WA_Left, 20, WA_Top, 30, WA_Width, 200, WA_Height, 80, WA_DragBar, TRUE,
                          WA_Activate, FALSE, TAG_END);
}

static void task(void (*func)(void))
{
    Forbid();
    running++;
    Permit();
    CreateNewProcTags(NP_Entry, (ULONG)func, NP_Name, (ULONG)"late tick", NP_StackSize, 8192, NP_Priority, 0, TAG_END);
}

static void close_other(void)
{
    CloseWindow(other);
    Forbid();
    running--;
}

static void mover(void)
{
    struct Window *mine = open_other();

    while (!stop && mine) {
        MoveWindow(mine, 1, 1);
        MoveWindow(mine, -1, -1);
        calls++;
    }
    if (mine)
        CloseWindow(mine);
    Forbid();
    running--;
}

/* -- LockIBase() -- */

static volatile WORD stage;

static void leaker(void)
{
    LockIBase(0);
    Forbid();
    running--;
}

/* ends inside CloseWindow(): RemTask() while it waits for a layer */
static struct Task *victim;

static void closes_and_goes(void)
{
    victim = FindTask(NULL);
    CloseWindow(other);
}

/* has the lock until it is told, and gives it back far too late */
static void holder(void)
{
    ULONG lock = LockIBase(0);

    stage = 1;
    while (stage == 1)
        Delay(1);
    UnlockIBase(lock);
    Forbid();
    stage = 3;
    running--;
}

static void locker(void)
{
    volatile LONG i;

    while (!stop) {
        ULONG lock = LockIBase(0);

        for (i = 0; i < 3000; i++)
            ;
        UnlockIBase(lock);
        calls++;
    }
    Forbid();
    running--;
}

static WORD ticks_in(WORD frames)
{
    WORD i, n = 0;

    nev = 0;
    pass(frames, 0);
    for (i = 0; i < nev; i++)
        n += ev[i].a;
    printf("  %d timer events, %d ticks in %d frames\n", nev, n, frames);
    return n;
}

/* one every 6 frames */
static BOOL ticks_come(void)
{
    return ticks_in(60) >= 8;
}

/* does a short LockIBase() hold the event up, and only as long as it lasts?  Twice:
 * lxa counts by two turns, and each has to be right. */
static BOOL short_lock(void)
{
    WORD i, good = 0;

    for (i = 0; i < 2; i++) {
        ULONG lock;
        BOOL held;

        begin();
        lock = LockIBase(0);
        pass(15, 0);
        held = nev == 2 && !ev[1].a;
        UnlockIBase(lock);
        if (ticks_come() && held)
            good++;
    }
    return good == 2;
}

/* IDCMP_SIZEVERIFY that nobody answers: OpenWindow() waits for its end */
static void question(void)
{
    struct Window *z, *q;
    struct IntuiMessage *m;
    LONG t;

    z = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 100, WA_Width, 200, WA_Height, 80, WA_SizeGadget, TRUE,
                       WA_DragBar, TRUE, WA_MinWidth, 60, WA_MinHeight, 40, WA_MaxWidth, 400, WA_MaxHeight, 200,
                       WA_Activate, TRUE, WA_IDCMP, IDCMP_SIZEVERIFY | IDCMP_MOUSEBUTTONS, TAG_END);
    Delay(20);
    go(z->LeftEdge + z->Width - 54, z->TopEdge + z->Height - 15);
    Delay(5);
    stage = 0;
    task(holder);
    while (!stage)
        Delay(1);
    Delay(8);
    down();
    Delay(12);
    m = (struct IntuiMessage *)GetMsg(z->UserPort);
    check("the program is asked", m && m->Class == IDCMP_SIZEVERIFY);
    t = now();
    q = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 20, WA_Width, 50, WA_Height, 30, WA_Activate, FALSE, TAG_END);
    t = now() - t;
    printf("  it ended after %ld ms\n", t);
    check("the question ends with the 31st timer event", t > 2800 && t < 3800);
    if (q)
        CloseWindow(q);
    press(IECODE_LBUTTON, FALSE);
    if (m)
        ReplyMsg((struct Message *)m);
    stage = 2;
    while (running)
        Delay(1);
    Delay(10);
    CloseWindow(z);
}

static WORD keys(void)
{
    struct IntuiMessage *m;
    WORD n = 0;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class == IDCMP_RAWKEY)
            n++;
        ReplyMsg((struct Message *)m);
    }
    return n;
}

int main(int argc, char **argv)
{
    WORD before;

    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    if (!LayersBase || !tick_init())
        return 20;
    if (argc > 1) {             /* not with lxa --rootless, which has no such question */
        question();
        goto out;
    }
    other = open_other();
    go(180, 60);

    begin();
    LockLayer(0, b->WLayer);
    task(close_other);
    pass(15, 0);
    check("the close waits for the layer, and the timer event for it", running == 1 && nev == 2 && !ev[1].a);
    write_event(IECLASS_RAWKEY, 0x20, 0);
    write_event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0);
    check("keys arrive meanwhile", keys() == 2);
    UnlockLayer(b->WLayer);
    while (running)
        pass(1, 0);
    before = nev;
    pass(20, 0);
    check("the timer events go on", nev >= before + 3 && ev[nev - 1].a);

    task(mover);
    task(mover);
    SetTaskPri(FindTask(NULL), 5);
    begin();
    pass(120, 0);
    printf("%d rounds, %d timer events in 120 frames\n", calls, nev - 1);
    check("calls that overlap all the time do not stop them", calls > 20 && nev - 1 >= 15 && ev[nev - 1].a);
    stop = TRUE;
    while (running)
        pass(1, 0);

    calls = 0;
    stop = FALSE;
    task(locker);
    task(locker);
    pass(20, 0);
    check("nor does LockIBase() of two tasks", ticks_in(200) >= 20 && calls > 20);
    stop = TRUE;
    while (running)
        pass(1, 0);

    stage = 0;
    task(holder);
    pass(220, 0);
    check("a task that keeps LockIBase() stops them for a while only", stage == 1 && ticks_come());
    stage = 2;
    while (running)
        pass(1, 0);
    check("when it gives it back, a short one holds them up again", short_lock());

    task(leaker);
    while (running)
        pass(1, 0);
    pass(200, 0);
    check("a task that ended with the lock stops them for a while only", ticks_come());
    check("a short LockIBase() holds them up again", short_lock());

    other = open_other();
    LockLayer(0, b->WLayer);
    task(close_other);
    pass(220, 0);
    check("a CloseWindow() that waits for long stops them for a while only", running == 1 && ticks_come());
    UnlockLayer(b->WLayer);
    while (running)
        pass(1, 0);
    check("when it is done, a short LockIBase() still holds them up", short_lock());

    other = open_other();
    LockLayer(0, b->WLayer);
    task(closes_and_goes);
    pass(10, 0);
    Forbid();
    RemTask(victim);
    running--;
    Permit();
    UnlockLayer(b->WLayer);
    pass(200, 0);
    check("a task that is removed in CloseWindow() stops them for a while only", ticks_come());
    check("and a short LockIBase() holds them up again after it", short_lock());

out:
    tick_exit();
    CloseLibrary(LayersBase);
    printf(failed ? "FAIL: %d\n" : "PASS: the end\n", failed);
    return failed ? 10 : 0;
}
