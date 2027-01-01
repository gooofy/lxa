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

#include <clib/alib_protos.h>
#include <clib/exec_protos.h>

#include "../check.h"

#define MAX_TASKS 250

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

static struct Task *g_main;
static ULONG g_news;           /* the sleeper tells the program something */
static ULONG g_wake;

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

/* Each Forbid() lasts until this task waits or is gone: whatever else runs, the program
 * does not get on before that. */
static void sleeper(void)
{
    g_wake = 1UL << AllocSignal(-1);
    Forbid();
    Signal(g_main, g_news);
    Wait(g_wake);
    Forbid();
    Signal(g_main, g_news);
}

static void follow(void)
{
    struct Task *input = FindTask((STRPTR)"input.device"), *task;
    struct entry *e;
    int first = -1;
    BOOL listed;

    Forbid();                   /* the new task does not run yet */
    task = CreateTask((STRPTR)"sleeper", g_main->tc_Node.ln_Pri, (APTR)sleeper, 2048);
    look();
    e = find(task);
    if (e)
        first = e->list;
    listed = g_main->tc_State != TS_RUN || find(g_main);
    Permit();
    if (!task)
    {
        g_rc = 20;
        return;
    }
    Wait(g_news);
    look();
    check("a new task is ready", first, TS_READY);
    check_true("the running task is in no list", !listed);
    print_all();
    e = find(task);
    check("the new task waits", e ? e->list : -1, TS_WAIT);
    check_true("for its signal", e && e->waits_for == g_wake);
    e = input ? find(input) : NULL;
    check("priority of input.device", e ? e->priority : -1, 20);

    Signal(task, g_wake);
    Wait(g_news);
    look();
    check_true("the new task has ended", !find(task));
}

int main(void)
{
    BYTE bit = AllocSignal(-1);

    if (bit < 0)
        return 20;
    g_news = 1UL << bit;
    g_main = FindTask(NULL);
    follow();
    FreeSignal(bit);
    return g_rc;
}
