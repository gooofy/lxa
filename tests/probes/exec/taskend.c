/*
 * Probe (Task S12j): the end of tasks and processes.  Each way to end leaves the
 * system stack where it was, and one that ends with a trace bit in its status
 * register is no problem for the next one.  How many of its last instructions are
 * traced is not printed.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/alib_protos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

#define ENDS 50

struct Task *g_me = NULL;
LONG g_ran = 0;
ULONG g_traced = 0, g_strange = 0;

extern void trap_code(void), trace_t1(void), trace_t0(void);

#define TRACE_ON(bits) "       movem.l a5-a6,-(sp)\n       move.l  4.w,a6\n       lea     8f,a5\n" \
                       "       jsr     -30(a6)\n       movem.l (sp)+,a5-a6\n       rts\n" \
                       "8:     or.w    #" bits ",(sp)\n       rte\n"
__asm__(
"       .text                                                                   \n"
"       .even                                                                   \n"
"       .globl  _trap_code, _trace_t1, _trace_t0                                \n"
"_trap_code:                            | number, frame                         \n"
"       addq.l  #1,_g_traced                                                    \n"
"       cmp.l   #9,(sp)                                                         \n"
"       beq.s   1f                                                              \n"
"       addq.l  #1,_g_strange                                                   \n"
"1:     addq.l  #4,sp                                                           \n"
"       rte                                                                     \n"
"_trace_t1:                                                                     \n" TRACE_ON("0x8000")
"_trace_t0:                                                                     \n" TRACE_ON("0x4000")
);

static ULONG system_stack(void)
{
    APTR s;

    Forbid();
    s = SuperState();
    UserState(s);
    Permit();
    return (ULONG)s;
}

static void returns(void)
{
    g_ran++;
}

static void removes_itself(void)
{
    g_ran++;
    RemTask(NULL);
}

static void exits(void)
{
    g_ran++;
    Exit(0);
}

static void waits(void)
{
    g_ran++;
    Wait(0);
}

static void traced_t1(void)
{
    FindTask(NULL)->tc_TrapCode = (APTR)trap_code;
    trace_t1();
    g_ran++;
}

static void traced_t0(void)
{
    FindTask(NULL)->tc_TrapCode = (APTR)trap_code;
    trace_t0();
    g_ran++;
}

static void process(void (*code)(void))
{
    CreateNewProcTags(NP_Entry, (ULONG)code, NP_Name, (ULONG)"probe child", TAG_DONE);
    Delay(1);
}

/* a task whose stack and structure exec frees at its end */
static struct Task *task(void (*code)(void))
{
    static struct { struct MemList ml; struct MemEntry more; } wanted;
    struct MemList *got;
    struct Task *t;

    wanted.ml.ml_NumEntries = 2;
    wanted.ml.ml_ME[0].me_Reqs = MEMF_PUBLIC | MEMF_CLEAR;
    wanted.ml.ml_ME[0].me_Length = sizeof(struct Task);
    wanted.ml.ml_ME[1].me_Reqs = MEMF_CLEAR;
    wanted.ml.ml_ME[1].me_Length = 4096;
    got = (struct MemList *)AllocEntry(&wanted.ml);
    if ((ULONG)got & 0x80000000)
        return NULL;
    t = (struct Task *)got->ml_ME[0].me_Addr;
    t->tc_SPLower = got->ml_ME[1].me_Addr;
    t->tc_SPUpper = (UBYTE *)t->tc_SPLower + 4096;
    t->tc_SPReg = t->tc_SPUpper;
    t->tc_Node.ln_Type = NT_TASK;
    t->tc_Node.ln_Name = "probe task";
    t->tc_MemEntry.lh_Head = (struct Node *)&t->tc_MemEntry.lh_Tail;
    t->tc_MemEntry.lh_TailPred = (struct Node *)&t->tc_MemEntry.lh_Head;
    AddHead(&t->tc_MemEntry, &got->ml_Node);
    AddTask(t, (APTR)code, NULL);
    Delay(1);
    return t;
}

static void show(const char *what, ULONG before)
{
    P_SECTION(what);
    P_LONG("ran", g_ran);
    P_LONG("system stack lost", (LONG)(before - system_stack()));
    probe_flush();
    g_ran = 0;
}

int main(void)
{
    ULONG before = system_stack();
    int i;

    g_me = FindTask(NULL);
    for (i = 0; i < ENDS; i++) process(returns);
    show("processes that return", before);
    for (i = 0; i < ENDS; i++) process(exits);
    show("processes with Exit()", before);
    for (i = 0; i < ENDS; i++) task(returns);
    show("tasks that return", before);
    for (i = 0; i < ENDS; i++) task(removes_itself);
    show("tasks with RemTask(NULL)", before);
    for (i = 0; i < ENDS; i++) RemTask(task(waits));
    show("tasks that wait and are removed", before);
    for (i = 0; i < 3; i++) process(traced_t0);
    show("processes with T0", before);
    P_BOOL("traced", g_traced > 3);
    P_LONG("other exceptions", (LONG)g_strange);
    g_traced = 0;
    for (i = 0; i < 3; i++) process(traced_t1);
    show("processes with T1", before);
    P_BOOL("traced", g_traced > 5);
    P_LONG("other exceptions", (LONG)g_strange);
    g_traced = 0;
    for (i = 0; i < 3; i++) task(traced_t1);
    show("tasks with T1", before);
    P_BOOL("traced", g_traced > 5);
    P_LONG("other exceptions", (LONG)g_strange);
    return 0;
}
