/*
 * SimpleTask: two tasks of the same priority, and neither ever waits: exec has to take the
 * processor away from each of them in turn.
 *
 * Returns 10 if the second task is not there, gets no turns or does not end.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/tasks.h>

#include <clib/alib_protos.h>
#include <clib/exec_protos.h>

#include "../check.h"

#define NAME   "busy neighbor"
#define TURNS  5
#define LOOKS  10000000     /* many seconds: it gets no turns */

static volatile ULONG g_rounds;
static volatile BOOL g_stop;
static struct Task *g_main;
static ULONG g_ended;

static void neighbor(void)
{
    while (!g_stop)
        g_rounds++;
    Forbid();               /* until this task is gone */
    Signal(g_main, g_ended);
}

/* how often the neighbor has worked while this task was not looking */
static int watch(void)
{
    ULONG seen = g_rounds, now;
    LONG looks;
    int turns = 0;

    for (looks = 0; looks < LOOKS && turns < TURNS; looks++)
    {
        now = g_rounds;
        if (now != seen)
            turns++;
        seen = now;
    }
    return turns;
}

int main(void)
{
    BYTE bit = AllocSignal(-1);
    struct Task *task;

    if (bit < 0)
        return 20;
    g_ended = 1UL << bit;
    g_main = FindTask(NULL);
    task = CreateTask((STRPTR)NAME, g_main->tc_Node.ln_Pri, (APTR)neighbor, 4096);
    if (task)
    {
        check_true("the task is known by its name", FindTask((STRPTR)NAME) == task);
        check("its turns", watch(), TURNS);
        g_stop = TRUE;
        Wait(g_ended);
        check_true("it has ended", FindTask((STRPTR)NAME) == NULL);
    }
    else
        g_rc = 20;
    FreeSignal(bit);
    return g_rc;
}
