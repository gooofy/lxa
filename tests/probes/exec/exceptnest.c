/*
 * Probe (Phase 281): the nesting counts in a task exception.  The program
 * waits at some Forbid() and Disable() nesting when the exception signal
 * comes: what the handler sees, with a Disable() and a Forbid() of its own,
 * and what the program has afterwards.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define STACK 4096

static struct Task *me;
static volatile int go, calls;
static volatile BYTE seen[6];
static ULONG except;

/* returns the exception signals to enable again */
__attribute__((used)) ULONG handler_c(ULONG signals)
{
    seen[0] = SysBase->IDNestCnt;
    Disable();
    seen[1] = SysBase->IDNestCnt;
    Enable();
    seen[2] = SysBase->IDNestCnt;
    seen[3] = SysBase->TDNestCnt;
    Forbid();
    seen[4] = SysBase->TDNestCnt;
    Permit();
    seen[5] = SysBase->TDNestCnt;
    calls++;
    return signals;
}

void handler(void);
asm(
"        .text                           \n"
"        .even                           \n"
"_handler:                               \n"
"        movem.l d1-d7/a0-a6,-(sp)       \n"
"        move.l  d0,-(sp)                \n"
"        jsr     _handler_c              \n"
"        addq.l  #4,sp                   \n"
"        movem.l (sp)+,d1-d7/a0-a6       \n"
"        rts                             \n"
);

static void helper(void)
{
    while (!go || ((volatile struct Task *)me)->tc_State != TS_WAIT)
        ;
    Signal(me, except);
    Signal(me, SIGBREAKF_CTRL_E);
}

static void run(int forbids, int disables)
{
    struct Task *t = AllocMem(sizeof(struct Task) + STACK, MEMF_PUBLIC | MEMF_CLEAR);
    BYTE id, td;
    int i;

    calls = go = 0;
    SetExcept(except, except);
    t->tc_Node.ln_Type = NT_TASK;
    t->tc_Node.ln_Pri = me->tc_Node.ln_Pri;
    t->tc_Node.ln_Name = "exceptnest helper";
    t->tc_SPLower = t + 1;
    t->tc_SPUpper = (UBYTE *)(t + 1) + STACK;
    t->tc_SPReg = t->tc_SPUpper;
    NewList(&t->tc_MemEntry);

    for (i = 0; i < forbids; i++)
        Forbid();
    for (i = 0; i < disables; i++)
        Disable();
    AddTask(t, (APTR)helper, NULL);
    go = 1;
    Wait(SIGBREAKF_CTRL_E);
    id = SysBase->IDNestCnt;
    td = SysBase->TDNestCnt;
    for (i = 0; i < disables; i++)
        Enable();
    for (i = 0; i < forbids; i++)
        Permit();
    SetExcept(0, except);

    probe_s("Forbid x");
    probe_dec(forbids);
    probe_s(" Disable x");
    probe_dec(disables);
    probe_s(": calls ");
    probe_dec(calls);
    probe_s(", IDNestCnt, Disable, Enable:");
    for (i = 0; i < 6; i++) {
        if (i == 3)
            probe_s(", TDNestCnt, Forbid, Permit:");
        probe_ch(' ');
        probe_dec(seen[i]);
    }
    probe_s(", after ");
    probe_dec(id);
    probe_ch('/');
    probe_dec(td);
    probe_ch('\n');
    Delay(3);
    FreeMem(t, sizeof(struct Task) + STACK);
}

int main(void)
{
    int f, d;

    me = FindTask(NULL);
    except = 1UL << AllocSignal(-1);
    me->tc_ExceptCode = (APTR)handler;
    for (d = 0; d < 2; d++)
        for (f = 0; f < 3; f++)
            run(f, d);
    return 0;
}
