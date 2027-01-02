/*
 * A timer event of input.device waits while a call changes a window (probe
 * intuition/ticklock).  On lxa nothing else may wait for that: keys reach their
 * window while another task's CloseWindow() waits for a layer, and two tasks that
 * are always in such a call, one or the other, do not stop the timer events.
 * AmigaOS 3.1 does neither: its input.device waits there, and moves the windows
 * itself.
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

int main(void)
{
    WORD before;

    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    if (!LayersBase || !tick_init())
        return 20;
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

    tick_exit();
    CloseLibrary(LayersBase);
    printf(failed ? "FAIL: %d\n" : "PASS: the end\n", failed);
    return failed ? 10 : 0;
}
