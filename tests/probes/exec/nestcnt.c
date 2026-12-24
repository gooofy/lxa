/*
 * Probe (Phase 281): Forbid() and Disable() nesting across a task switch.
 * What the program sees in SysBase before and after a call that really
 * waits, what another task sees meanwhile, and whether Forbid() still keeps
 * other tasks out afterwards.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define STACK 4096
#define SIG   SIGBREAKF_CTRL_E

enum { OBTAIN, SHARED, WAIT, WAITPORT, DELAY, OPS };
static const char *const names[OPS] =
    { "ObtainSemaphore", "ObtainSemaphoreShared", "Wait", "WaitPort", "Delay" };

static struct SignalSemaphore sem;
static struct MsgPort *port;
static struct Message msg;
static struct Task *me;
static volatile int op, held, go, finished;
static volatile BYTE other_td, other_id;
static volatile ULONG count, ticks;
static volatile BOOL stop;
static struct Interrupt server;

static struct Task *task(const char *name, void (*code)(void), BYTE pri)
{
    struct Task *t = AllocMem(sizeof(struct Task) + STACK, MEMF_PUBLIC | MEMF_CLEAR);

    t->tc_Node.ln_Type = NT_TASK;
    t->tc_Node.ln_Pri = pri;
    t->tc_Node.ln_Name = (char *)name;
    t->tc_SPLower = t + 1;
    t->tc_SPUpper = (UBYTE *)(t + 1) + STACK;
    t->tc_SPReg = t->tc_SPUpper;
    NewList(&t->tc_MemEntry);
    AddTask(t, (APTR)code, NULL);
    return t;
}

/* runs while the program waits, and lets it go on */
static void helper(void)
{
    if (op == OBTAIN || op == SHARED)
        ObtainSemaphore(&sem);
    held = 1;
    while (!go || ((volatile struct Task *)me)->tc_State != TS_WAIT)
        ;
    other_id = SysBase->IDNestCnt;
    other_td = SysBase->TDNestCnt;
    if (op == OBTAIN || op == SHARED)
        ReleaseSemaphore(&sem);
    else if (op == WAIT)
        Signal(me, SIG);
    else if (op == WAITPORT)
        PutMsg(port, &msg);
    /* ends inside Forbid(): that must not stay behind either */
    Forbid();
    Forbid();
    finished = 1;
}

static void counter(void)
{
    while (!stop)
        count++;
    Forbid();
    finished = 1;
}

static LONG vblank(void)
{
    ticks++;
    return 0;
}

/* does the counter get on in this time (longer than a quantum)? */
static BOOL counts(void)
{
    ULONG vb = ticks, before = count;

    while (ticks - vb < 12)
        ;
    return count != before;
}

static void nest(const char *label)
{
    BYTE id = SysBase->IDNestCnt, td = SysBase->TDNestCnt;

    probe_s(label);
    probe_dec(id);
    probe_ch('/');
    probe_dec(td);
}

static void run(int which, int forbids, int disables)
{
    struct Task *h, *c;
    BYTE id, td;
    BOOL out, in;
    int i;

    op = which;
    held = go = finished = 0;
    SetSignal(0, SIG);
    h = task("nestcnt helper", helper, me->tc_Node.ln_Pri);
    while (!held)
        Delay(1);

    for (i = 0; i < forbids; i++)
        Forbid();
    for (i = 0; i < disables; i++)
        Disable();
    go = 1;
    switch (which) {
    case OBTAIN:   ObtainSemaphore(&sem); break;
    case SHARED:   ObtainSemaphoreShared(&sem); break;
    case WAIT:     Wait(SIG); break;
    case WAITPORT: WaitPort(port); break;
    case DELAY:    Delay(5); break;
    }
    id = SysBase->IDNestCnt;
    td = SysBase->TDNestCnt;
    for (i = 0; i < disables; i++)
        Enable();
    if (which == OBTAIN || which == SHARED)
        ReleaseSemaphore(&sem);
    if (which == WAITPORT)
        GetMsg(port);

    /* does what is left of the nesting, at least one Forbid(), still work? */
    if (!forbids)
        Forbid();
    count = 0;
    stop = FALSE;
    c = task("nestcnt counter", counter, me->tc_Node.ln_Pri);
    in = counts();
    for (i = 0; i < (forbids ? forbids : 1); i++)
        Permit();
    out = counts();
    stop = TRUE;

    probe_s(names[which]);
    probe_s(" Forbid x");
    probe_dec(forbids);
    if (disables)
        probe_s(" Disable");
    probe_s(": after ");
    probe_dec(id);
    probe_ch('/');
    probe_dec(td);
    probe_s(", other task ");
    probe_dec(other_id);
    probe_ch('/');
    probe_dec(other_td);
    probe_s(in ? ", Forbid() lets another task run" : ", Forbid() excludes");
    probe_s(out ? "" : ", counter never ran");
    nest(", undone ");
    probe_ch('\n');
    Delay(3);
    FreeMem(h, sizeof(struct Task) + STACK);
    FreeMem(c, sizeof(struct Task) + STACK);
}

int main(void)
{
    int i, f;

    me = FindTask(NULL);
    port = CreateMsgPort();
    if (!port)
        return 20;
    msg.mn_Length = sizeof(msg);
    InitSemaphore(&sem);
    server.is_Node.ln_Type = NT_INTERRUPT;
    server.is_Node.ln_Name = "nestcnt";
    server.is_Code = (void (*)())vblank;
    AddIntServer(INTB_VERTB, &server);
    nest("IDNestCnt/TDNestCnt at start ");
    probe_ch('\n');
    for (i = 0; i < OPS; i++)
        for (f = 0; f < 3; f++)
            run(i, f, 0);
    run(WAIT, 0, 1);
    run(WAIT, 2, 1);
    RemIntServer(INTB_VERTB, &server);
    DeleteMsgPort(port);
    return 0;
}
