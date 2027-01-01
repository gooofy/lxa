/*
 * TaskList: the tasks in exec's two lists, and a task of its own on the way through them.
 *
 * Returns 10 if a task is in the wrong list.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/dos.h>

#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>

#include "../check.h"

#define MAX_TASKS 100

extern struct ExecBase *SysBase;

struct entry
{
    struct Task *task;
    ULONG waits_for;
    BYTE priority;
    UBYTE state;            /* as the task says */
    UBYTE list;             /* the state that its list stands for */
    char name[28];
};

static struct entry g_tasks[MAX_TASKS];
static int g_count;

/* only with interrupts off */
static void note(struct List *list, UBYTE state)
{
    struct Node *node;

    for (node = list->lh_Head; node->ln_Succ && g_count < MAX_TASKS; node = node->ln_Succ)
    {
        struct entry *e = &g_tasks[g_count++];

        e->task = (struct Task *)node;
        e->waits_for = e->task->tc_SigWait;
        e->priority = node->ln_Pri;
        e->state = e->task->tc_State;
        e->list = state;
        strncpy(e->name, node->ln_Name ? node->ln_Name : "?", sizeof(e->name) - 1);
    }
}

static void look(void)
{
    g_count = 0;
    Disable();
    note(&SysBase->TaskReady, TS_READY);
    note(&SysBase->TaskWait, TS_WAIT);
    Enable();
}

static struct entry *find(const struct Task *task)
{
    int i;

    for (i = 0; i < g_count; i++)
        if (g_tasks[i].task == task)
            return &g_tasks[i];
    return NULL;
}

static void print_all(void)
{
    BOOL right = TRUE;
    int i;

    for (i = 0; i < g_count; i++)
    {
        struct entry *e = &g_tasks[i];

        printf("%4d %s %08lx %s\n", e->priority, e->list == TS_READY ? "ready" : "waits",
               (unsigned long)e->waits_for, e->name);
        right = right && e->state == e->list;
    }
    check_true("each task has the state of its list", right);
}

static void sleeper(void)
{
    Wait(SIGBREAKF_CTRL_E);
}

int main(void)
{
    struct Task *me = FindTask(NULL), *input = FindTask((STRPTR)"input.device"), *task;
    struct entry *e;

    /* of lower priority: it does not run before this program waits */
    task = CreateTask((STRPTR)"sleeper", me->tc_Node.ln_Pri - 1, (APTR)sleeper, 2048);
    look();
    if (!task)
        return 20;
    e = find(task);
    check("a new task is ready", e ? e->list : -1, TS_READY);
    check_true("the running task is in no list", me->tc_State == TS_RUN && !find(me));

    Delay(5);
    look();
    print_all();
    e = find(task);
    check("the new task waits", e ? e->list : -1, TS_WAIT);
    check("for its signal", e ? e->waits_for : 0, SIGBREAKF_CTRL_E);
    e = input ? find(input) : NULL;
    check("input.device waits, with priority", e && e->list == TS_WAIT ? e->priority : -1, 20);

    Signal(task, SIGBREAKF_CTRL_E);
    Delay(5);
    look();
    check_true("the new task has ended", !find(task));
    return g_rc;
}
