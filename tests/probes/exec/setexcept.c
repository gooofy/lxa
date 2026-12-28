/*
 * Probe: when a task's exception comes.
 *
 * The task has a signal and enables its exception with SetExcept(), or has it
 * enabled and signals itself, plain and inside Forbid() and Disable().
 *
 * A line is the order of events: "S" SetExcept() or Signal() has returned, "w"
 * at least 3 frames of work went by, "p" Permit() and "e" Enable() have returned,
 * "x" the handler, "." the exception came only during the work that follows,
 * within a frame, or "?", later.  Behind it: the nesting counts that the handler
 * saw, how often a task was dispatched meanwhile, and whether another busy task
 * of the same priority had the CPU before the handler or between it and the task.
 */
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <devices/timer.h>
#include <clib/alib_protos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/timer_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/timer.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct Device *TimerBase;

#define PRI 30

static struct Task *me;
static struct Task other;
static UBYTE stack[4096];
static ULONG sig;
static char line[40];
static volatile WORD len, calls, id, td;
static volatile ULONG spins;
static ULONG enable;                   /* what the handler returns */
static ULONG got, data_seen, base_seen;
static volatile ULONG result;

static void put(char c)
{
    if (len < (WORD)sizeof(line) - 1)
        line[len++] = c;
}

__attribute__((used)) ULONG handler_c(ULONG signals, ULONG data, ULONG base)
{
    id = SysBase->IDNestCnt;
    td = SysBase->TDNestCnt;
    got = signals;
    data_seen = data;
    base_seen = base;
    calls++;
    put('x');
    return enable;
}

void handler(void);
asm("\t.text\n\t.even\n"
    "_handler:\n"
    "\tmovem.l d1-d7/a0-a6,-(sp)\n"
    "\tmovem.l d0/a1/a6,-(sp)\n"        /* d0 is first: signals, data, base */
    "\tjsr _handler_c\n"
    "\tlea 12(sp),sp\n"
    "\tmovem.l (sp)+,d1-d7/a0-a6\n"
    "\trts\n");

static void busy(void)
{
    for (;;)
        spins++;
}

static ULONG ms(void)
{
    struct EClockVal a;
    ULONG per_ms = ReadEClock(&a) / 1000;

    return a.ev_lo / per_ms;
}

static void work(ULONG n)
{
    ULONG t = ms();

    while (ms() - t < n)
        ;
}

/* waits for the timer: the other one may run until then */
static struct timerequest *g_tr;
static void next_frame(void)
{
    g_tr->tr_node.io_Command = TR_ADDREQUEST;
    g_tr->tr_time.tv_secs = 0;
    g_tr->tr_time.tv_micro = 1000;
    DoIO((struct IORequest *)g_tr);
}

enum { SETEXCEPT, SIGNAL };
enum { PLAIN, FORBID, DISABLE, FORBID_DISABLE, DISABLE_FORBID, FORBID_WORK, LOOK, LOOK_DISABLE, CASES };
#define LOOK_FLAG 0x8000                /* SysFlags: somebody asked for a look at the ready list */

static void run(const char *name, int how, int inside, int with_other)
{
    ULONG t, disp, spun;
    WORD i, tries = 0;

again:
    SetExcept(0, sig);
    SetSignal(0, sig);
    if (how == SIGNAL)
        SetExcept(sig, sig);
    else
        SetSignal(sig, sig);
    if (with_other) {
        memset(&other, 0, sizeof(other));
        other.tc_Node.ln_Type = NT_TASK;
        other.tc_Node.ln_Pri = PRI;
        other.tc_Node.ln_Name = (char *)"setexcept";
        other.tc_SPLower = stack;
        other.tc_SPUpper = other.tc_SPReg = stack + sizeof(stack);
        NewList(&other.tc_MemEntry);
        AddTask(&other, (APTR)busy, NULL);
    }
    /* a new turn, at the beginning of a frame: this one has a frame to itself */
    SetTaskPri(me, PRI + 1);
    next_frame();
    SetTaskPri(me, PRI);
    /* the flag may be left over from the interrupt; the next one takes it away */
    while (*(volatile UWORD *)&SysBase->SysFlags & LOOK_FLAG)
        ;
    len = calls = 0;
    disp = SysBase->DispCount;
    spun = spins;

    if (inside == LOOK || inside == LOOK_DISABLE)
        Disable();
    if (inside == LOOK || inside == LOOK_DISABLE)
        SysBase->SysFlags |= LOOK_FLAG;
    if (inside == LOOK)
        Enable();
    if (inside == FORBID || inside == FORBID_DISABLE || inside == FORBID_WORK)
        Forbid();
    if (inside == DISABLE || inside == FORBID_DISABLE || inside == DISABLE_FORBID)
        Disable();
    if (inside == DISABLE_FORBID)
        Forbid();
    if (how == SETEXCEPT)
        result = SetExcept(sig, sig);
    else if (how == SIGNAL)
        Signal(me, sig);
    put('S');
    if (inside == FORBID_WORK) {
        work(65);
        put('w');
    }
    if (inside == FORBID || inside == FORBID_DISABLE || inside == FORBID_WORK) {
        Permit();
        put('p');
    }
    if (inside == DISABLE || inside == FORBID_DISABLE || inside == DISABLE_FORBID || inside == LOOK_DISABLE) {
        Enable();
        put('e');
    }
    if (inside == DISABLE_FORBID) {
        Permit();
        put('p');
    }
    if (!calls) {
        t = ms();
        while (!calls && ms() - t < 200)
            ;
        t = ms() - t;
        i = len;
        if (calls)
            line[i - 1] = t <= 21 ? '.' : '?', line[i] = 'x', len = i + 1;
    }
    line[len] = 0;
    disp = SysBase->DispCount - disp;
    spun = spins - spun;
    Forbid();
    if (with_other)
        RemTask(&other);
    Permit();
    /* the next interrupt does it, and one may be waiting for Enable() */
    if ((inside == FORBID_DISABLE || inside == LOOK_DISABLE) && line[len - 1] == 'e' && ++tries < 10)
        goto again;

    probe_s("  ");
    probe_s(name);
    probe_s(": ");
    probe_s(line);
    probe_s(", IDNestCnt ");
    probe_dec(id);
    probe_s(", TDNestCnt ");
    probe_dec(td);
    probe_s(", dispatched ");
    probe_dec(disp);
    probe_s(spun ? ", other ran" : "");
    if (how == SETEXCEPT && inside < LOOK) {    /* 3.1's is undefined with the flag set */
        probe_s(", result ");
        probe_hex(result, 8);
    }
    probe_ch('\n');
}

int main(void)
{
    static const char *const names[] = { "plain", "in Forbid()", "in Disable()", "in Forbid() Disable()",
                                         "in Disable() Forbid()", "in Forbid(), 65 ms",
                                         "with bit 15 of SysFlags set", "with bit 15 set, in Disable()" };
    static struct timerequest tr;
    BYTE old;
    WORD how, i, o;

    if (OpenDevice((STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;
    tr.tr_node.io_Message.mn_ReplyPort = CreateMsgPort();
    g_tr = &tr;
    me = FindTask(NULL);
    sig = 1L << AllocSignal(-1);
    me->tc_ExceptCode = (APTR)handler;
    me->tc_ExceptData = (APTR)0x12345678;
    old = SetTaskPri(me, PRI);
    for (o = 0; o < 2; o++)
        for (how = SETEXCEPT; how <= SIGNAL; how++) {
            probe_s(how == SETEXCEPT ? "SetExcept()" : "Signal()");
            probe_s(o ? ", another busy task\n" : "\n");
            for (i = 0; i < CASES; i++)
                run(names[i], how, i, o);
        }

    P_SECTION("the handler");
    P_BOOL("D0 is the signal", got == sig);
    P_HEX("A1", data_seen);
    P_BOOL("A6 is SysBase", base_seen == (ULONG)SysBase);
    P_BOOL("the signal is gone", !(SetSignal(0, 0) & sig));
    P_BOOL("the exception is off", !(SetExcept(0, 0) & sig));
    enable = sig;                       /* the handler switches it on again */
    calls = 0;
    SetExcept(sig, sig);
    Signal(me, sig);
    work(25);
    P_BOOL("returned: the exception is on", SetExcept(0, 0) & sig);
    Signal(me, sig);
    work(25);
    P_LONG("calls", calls);

    SetExcept(0, sig);
    SetTaskPri(me, old);
    DeleteMsgPort(tr.tr_node.io_Message.mn_ReplyPort);
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
