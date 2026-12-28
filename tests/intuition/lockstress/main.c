/*
 * Tasks with different priorities take layers in every way there is, some of them
 * while they have one already: LockLayer() and drawing in a window further on,
 * LockLayerInfo(), LockLayers(), MoveWindow(), OpenWindow(), ClipBlit() between two
 * windows, a semaphore of their own around it, AttemptSemaphore() and shared
 * semaphores.  The order they do it in can be followed by all of them without a
 * circle, so nobody may ever wait for good (src/rom/lxa_locks.c):
 *
 *   the program's semaphore, then the windows' layers from the first to the last,
 *   then Layer_Info; only task 0 changes the layers while it has one, the first.
 *
 * The arguments are the seed and how often each task does something (150).  Not for AmigaOS 3.1: there a task that has a layer and
 * draws in another one hangs when a third one changes the layers.
 */
#include "../../probes/intuition/menusess.h"
#include <stdlib.h>

#define TASKS   6
#define WINDOWS 4

static struct Window *g_w[WINDOWS];
static struct SignalSemaphore g_sem;
static volatile int g_next, g_running;
static volatile ULONG g_rounds[TASKS];
static const char *volatile g_at[TASKS];
static volatile UBYTE g_owner[WINDOWS];         /* who has the layer: a check of the locks */
static volatile BOOL g_wrong;
static ULONG g_seed, g_times;

static ULONG rnd(ULONG *seed, ULONG n)
{
    *seed = *seed * 1103515245UL + 12345;
    return (*seed >> 16) % n;
}

static void pause_a_bit(ULONG *seed)
{
    if (!rnd(seed, 3))
        WaitTOF();
}

/* the layer is nobody else's between LockLayer() and UnlockLayer() */
static void have(int me, int w)
{
    if (g_owner[w] && g_owner[w] != me + 1)
        g_wrong = TRUE;
    g_owner[w] = me + 1;
}

static void a_round(int me, ULONG *seed)
{
    struct Layer_Info *li = &g_s->LayerInfo;
    int first = rnd(seed, WINDOWS), next, own = rnd(seed, 3), what = rnd(seed, 6);
    struct Window *w;

    if (own == 0) {
        g_at[me] = "its semaphore";
        ObtainSemaphore(&g_sem);
    } else if (own == 1) {
        g_at[me] = "its semaphore, shared";
        ObtainSemaphoreShared(&g_sem);
    }
    switch (what) {
    case 0:     /* a layer, then others behind it */
        g_at[me] = "LockLayer";
        LockLayer(0, g_w[first]->WLayer);
        have(me, first);
        for (next = first; next < WINDOWS; next++) {
            pause_a_bit(seed);
            g_at[me] = "drawing with a layer locked";
            RectFill(g_w[next]->RPort, 10, 15, 40, 30);
            if (g_owner[first] != me + 1)
                g_wrong = TRUE;
        }
        if (rnd(seed, 2)) {
            g_at[me] = "LockLayerInfo with a layer locked";
            LockLayerInfo(li);
            UnlockLayerInfo(li);
        }
        g_owner[first] = 0;
        UnlockLayer(g_w[first]->WLayer);
        break;
    case 1:     /* task 0: a change with the first layer locked */
        if (me == 0) {
            LockLayer(0, g_w[0]->WLayer);
            have(me, 0);
            pause_a_bit(seed);
        }
        g_at[me] = "MoveWindow";
        MoveWindow(g_w[first], rnd(seed, 2) ? 1 : -1, 0);
        if (me == 0) {
            if (g_owner[0] != 1)
                g_wrong = TRUE;
            g_owner[0] = 0;
            UnlockLayer(g_w[0]->WLayer);
        }
        break;
    case 2:
        g_at[me] = "OpenWindow";
        w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, rnd(seed, 400), WA_Top, 20 + rnd(seed, 100),
                           WA_Width, 150, WA_Height, 60, WA_Activate, FALSE, TAG_END);
        if (w) {
            g_at[me] = "CloseWindow";
            CloseWindow(w);
        }
        break;
    case 3:
        g_at[me] = "LockLayers";
        LockLayers(li);
        for (next = 0; next < WINDOWS; next++)
            have(me, next);
        pause_a_bit(seed);
        for (next = 0; next < WINDOWS; next++)
            have(me, next);
        for (next = 0; next < WINDOWS; next++)
            g_owner[next] = 0;
        UnlockLayers(li);
        break;
    case 4:
        g_at[me] = "ClipBlit";
        next = rnd(seed, WINDOWS);
        ClipBlit(g_w[first]->RPort, 10, 15, g_w[next]->RPort, 60, 20, 30, 20, 0xc0);
        break;
    case 5:
        g_at[me] = "AttemptSemaphore";
        if (AttemptSemaphore(&g_w[first]->WLayer->Lock)) {
            have(me, first);
            pause_a_bit(seed);
            have(me, first);
            g_owner[first] = 0;
            ReleaseSemaphore(&g_w[first]->WLayer->Lock);
        }
        break;
    }
    if (own < 2)
        ReleaseSemaphore(&g_sem);
    g_at[me] = "";
}

static void worker(void)
{
    int me = g_next;
    ULONG seed = g_seed * 77 + me * 999;

    SetTaskPri(FindTask(NULL), me % 3 - 1);
    g_next = -1;
    while (g_rounds[me] < g_times) {
        a_round(me, &seed);
        g_rounds[me]++;
    }
    Forbid();
    g_running--;
}

int main(int argc, char **argv)
{
    int i;

    g_seed = argc > 1 ? atoi(argv[1]) : 1;
    g_times = argc > 2 ? atoi(argv[2]) : 150;
    SetTaskPri(FindTask(NULL), 3);
    if (!setup())
        return 20;
    InitSemaphore(&g_sem);
    for (i = 0; i < WINDOWS; i++)
        g_w[i] = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20 + i * 90, WA_Top, 30 + i * 20,
                                WA_Width, 200, WA_Height, 80, WA_Activate, FALSE,
                                i & 1 ? WA_SimpleRefresh : WA_SmartRefresh, TRUE, TAG_END);
    for (i = 0; i < TASKS; i++) {
        g_running++;
        g_at[i] = "";
        g_next = i;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, NP_Name, (ULONG)"locks", TAG_END);
        while (g_next != -1)
            Delay(1);
    }
    for (i = 0; i < 6000 && g_running; i++)
        Delay(1);
    if (g_running) {
        printf("FAIL: %d tasks wait for good\n", g_running);
        for (i = 0; i < TASKS; i++)
            printf("  task %d: %lu rounds, %s\n", i, g_rounds[i], g_at[i]);
        return 20;
    }
    printf("PASS: all tasks are done after %d ticks\n", i);
    printf("%s: a locked layer is nobody else's\n", g_wrong ? "FAIL" : "PASS");
    for (i = 0; i < WINDOWS; i++)
        CloseWindow(g_w[i]);
    printf("%s: the layers are free\n", layers_free() ? "PASS" : "FAIL");
    printf("%s: input.device goes on\n", finish_events() ? "PASS" : "FAIL");
    cleanup();
    puts("PASS: the end");
    return 0;
}
