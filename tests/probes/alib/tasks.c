/*
 * Probe: amiga.lib CreateTask() and DeleteTask(): name, priority, stack, memory
 * list, a task that runs and ends by itself or is removed, no memory left.
 */
#include <dos/dosextens.h>
#include "alibprobe.h"

static struct Task *parent, *self;
static volatile ULONG ran, inside;
static ULONG sigmask;

static void child(void)
{
    ULONG here;

    self = FindTask(NULL);
    inside = (ULONG)&here > (ULONG)self->tc_SPLower && (ULONG)&here < (ULONG)self->tc_SPUpper;
    ran++;
    Signal(parent, sigmask);
}

static void waits(void)
{
    ran++;
    Signal(parent, sigmask);
    Wait(0);
}

static void show(const char *label, struct Task *task, ULONG stack)
{
    struct MemList *ml;
    int i;

    P_SECTION(label);
    P_NULL("task", task);
    if (!task)
        return;
    P_LONG("type", task->tc_Node.ln_Type);
    P_STR("name", task->tc_Node.ln_Name);
    P_LONG("pri", task->tc_Node.ln_Pri);
    P_LONG("stack", (LONG)((ULONG)task->tc_SPUpper - (ULONG)task->tc_SPLower));
    P_BOOL("stack pointer within it", (ULONG)task->tc_SPReg > (ULONG)task->tc_SPLower &&
           (ULONG)task->tc_SPReg < (ULONG)task->tc_SPUpper);
    for (ml = (struct MemList *)task->tc_MemEntry.lh_Head; ml->ml_Node.ln_Succ; ml = (struct MemList *)ml->ml_Node.ln_Succ) {
        P_LONG("memory list, entries", ml->ml_NumEntries);
        for (i = 0; i < ml->ml_NumEntries; i++)
            P_STR("  entry", ml->ml_ME[i].me_Addr == (APTR)task ? "the task" :
                  ml->ml_ME[i].me_Addr == task->tc_SPLower ? "the stack" : "something else");
    }
}

int main(void)
{
    BYTE sig = AllocSignal(-1);
    struct Task *task;

    parent = FindTask(NULL);
    sigmask = 1UL << sig;

    all_from_here();
    task = CreateTask((STRPTR)"alib probe", -5, (APTR)child, 4000);
    show("CreateTask(name, -5, entry, 4000)", task, 4000);
    P_BOOL("FindTask", FindTask((STRPTR)"alib probe") == task);
    DeleteTask(task);
    P_NULL("FindTask after DeleteTask", FindTask((STRPTR)"alib probe"));
    all_back("removed before it ran");

    all_from_here();
    task = CreateTask(NULL, 127, (APTR)child, 4001);
    show("CreateTask(NULL, 127, entry, 4001)", task, 4001);
    DeleteTask(task);
    all_back("removed before it ran");

    P_SECTION("a task that returns");
    task = CreateTask((STRPTR)"alib probe", 20, (APTR)child, 4000);
    Wait(sigmask);
    Delay(1);
    P_LONG("ran", ran);
    P_BOOL("is the one CreateTask() returned", self == task);
    P_BOOL("on its stack", inside);
    P_NULL("FindTask", FindTask((STRPTR)"alib probe"));

    P_SECTION("a task that waits is removed");
    task = CreateTask((STRPTR)"alib probe", 20, (APTR)waits, 4000);
    Wait(sigmask);
    Delay(5);
    P_BOOL("FindTask", FindTask((STRPTR)"alib probe") == task);
    DeleteTask(task);
    P_LONG("ran", ran);
    P_NULL("FindTask after DeleteTask", FindTask((STRPTR)"alib probe"));

    P_SECTION("nothing left");
    all_from_here();
    P_NULL("stack of 1.5 GB", CreateTask((STRPTR)"alib probe", 0, (APTR)child, 0x60000000));
    P_NULL("FindTask", FindTask((STRPTR)"alib probe"));
    all_back("no memory for the stack");
    all_from_here();
    memory_gone();
    task = CreateTask((STRPTR)"alib probe", 0, (APTR)child, 4000);
    memory_here();
    P_NULL("without memory", task);
    all_back("no memory");

    FreeSignal(sig);
    return 0;
}
