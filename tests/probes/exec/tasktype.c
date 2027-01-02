/*
 * Probe (Task S4): tasks whose ln_Type is not NT_TASK.  AmigaBASIC adds its
 * tasks with 0 and never looks at it again; so do other programs that only fill
 * in the stack.  AddTask() leaves it as it is, and no call asks for it.
 */
#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/execbase.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"
#include "subtask.h"

extern struct ExecBase *SysBase;

static struct Task *mainTask, *self;
static struct MsgPort port;
static volatile ULONG got, before;
static volatile BYTE oldpri, typeinside;
static volatile int steps;

static void sub(void)
{
    self = FindTask(NULL);
    typeinside = self->tc_Node.ln_Type;
    got = Wait(SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D);
    steps++;
    Signal(mainTask, SIGBREAKF_CTRL_F);
    WaitPort(&port);
    GetMsg(&port);
    before = SetSignal(0, SIGBREAKF_CTRL_E);
    oldpri = SetTaskPri(self, 2);
    steps++;
    Forbid();
    Signal(mainTask, SIGBREAKF_CTRL_F);
}

static void forever(void)
{
    steps++;
    for (;;)
        Wait(0);
}

/* start_task(), with another type */
static struct Task *start(const char *name, void (*fn)(void), BYTE pri, UBYTE type)
{
    struct SubTask *st = AllocMem(sizeof(struct SubTask), MEMF_PUBLIC | MEMF_CLEAR);
    int i;

    for (i = 0; name[i]; i++)
        st->name[i] = name[i];
    st->tc.tc_Node.ln_Type = type;
    st->tc.tc_Node.ln_Pri = pri;
    st->tc.tc_Node.ln_Name = st->name;
    st->tc.tc_SPLower = st->stack;
    st->tc.tc_SPUpper = st->stack + SUBTASK_STACK;
    st->tc.tc_SPReg = st->stack + SUBTASK_STACK;
    P_BOOL("AddTask() returns the task", AddTask(&st->tc, (APTR)fn, NULL) == &st->tc);
    return &st->tc;
}

static void try(UBYTE type)
{
    struct Message msg;
    struct Task *t;
    UBYTE state;
    ULONG sigs;
    int n;

    probe_s("-- ln_Type ");
    probe_dec(type);
    probe_ch('\n');
    steps = 0;
    SetSignal(0, SIGBREAKF_CTRL_F);
    port.mp_Node.ln_Type = NT_MSGPORT;
    port.mp_Flags = PA_SIGNAL;
    port.mp_SigBit = SIGBREAKB_CTRL_E;
    port.mp_MsgList.lh_Head = (struct Node *)&port.mp_MsgList.lh_Tail;
    port.mp_MsgList.lh_Tail = NULL;
    port.mp_MsgList.lh_TailPred = (struct Node *)&port.mp_MsgList.lh_Head;
    msg.mn_ReplyPort = NULL;
    msg.mn_Length = sizeof(msg);

    t = start("lxaprobe type", sub, 1, type);
    port.mp_SigTask = t;
    P_BOOL("FindTask(NULL) in it", self == t);
    P_LONG("ln_Type in it", typeinside);
    P_BOOL("FindTask(name)", FindTask((STRPTR)"lxaprobe type") == t);
    P_LONG("tc_State while it waits", t->tc_State);
    P_LONG("SetTaskPri(-1)", SetTaskPri(t, -1));
    Signal(t, SIGBREAKF_CTRL_D);
    state = t->tc_State;
    n = steps;
    P_LONG("tc_State after Signal(), it has less priority", state);
    P_LONG("it has run", n);
    Wait(SIGBREAKF_CTRL_F);
    P_HEX("Wait() gave it", got);
    Forbid();
    SetTaskPri(t, 1);
    Signal(t, SIGBREAKF_CTRL_C);
    sigs = t->tc_SigRecvd & SIGBREAKF_CTRL_C;
    PutMsg(&port, &msg);
    Permit();
    P_HEX("tc_SigRecvd after a signal it does not wait for", sigs);
    Wait(SIGBREAKF_CTRL_F);
    P_LONG("a message woke it", steps == 2);
    P_HEX("SetSignal() gave it", before & SIGBREAKF_CTRL_C);
    P_LONG("SetTaskPri() gave it", oldpri);
    Delay(2);
    P_NULL("FindTask(name) after its end", FindTask((STRPTR)"lxaprobe type"));
    P_LONG("tc_State", t->tc_State);
    P_LONG("ln_Type", t->tc_Node.ln_Type);
    free_task(t);

    steps = 0;
    t = start("lxaprobe type2", forever, 1, type);
    P_LONG("another one runs", steps);
    RemTask(t);
    P_NULL("FindTask(name) after RemTask()", FindTask((STRPTR)"lxaprobe type2"));
    P_LONG("tc_State", t->tc_State);
    P_LONG("ln_Type", t->tc_Node.ln_Type);
    Delay(2);
    free_task(t);
}

int main(void)
{
    mainTask = FindTask(NULL);
    SetTaskPri(mainTask, 0);
    try(NT_UNKNOWN);
    try(NT_TASK);
    try(NT_INTERRUPT);
    try(NT_MSGPORT);
    try(NT_PROCESS);
    try(NT_USER);
    try(255);
    return 0;
}
