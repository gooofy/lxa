/*
 * Probe: whose turn it is among tasks of the same priority (ExecBase.Quantum,
 * Elapsed and SysFlags), and what ends a turn.
 *
 * Everything measured has a priority above the system's tasks, so nothing else
 * comes in between.  Time is counted in ticks: a vertical blank in which exec
 * counts Elapsed down.  Two servers, of priority 1 and -1, see it change; that
 * exec does it in a server of priority 0 is part of the probe.
 *
 * A line is the CPU's history: " 1:" task 1 has it, then each value of Elapsed
 * it sees ("+" above 9); "q" and "s" behind it when SysFlags has bit 14 (the turn is over) or
 * bit 15 (look at the ready list) set; "|" exec started the same task again.
 * Task 0 marks what it does with letters: a before, b after, f, g in between.
 *
 * Bit 15 stays until the next interrupt, and any one will do.  The lines that show
 * it are measured again when one came in between: it may come at any time, on lxa
 * 2 ms after the last (lxa_wait_program_exit()).
 */
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/tasks.h>
#include <hardware/intbits.h>
#include <devices/timer.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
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

#define TASKS   3
#define PRI     30
#define SIG_M   (1L << 12)
#define SIG     (1L << 13)
#define SIG_SELF (1L << 14)
#define FL_OVER 0x4000
#define FL_LOOK 0x8000

static struct Task *m;                  /* main, of a higher priority than all of them */
static struct Task task[TASKS];
static UBYTE stack[TASKS][4096];
static char line[400];
static volatile WORD len, owner, run;
static volatile WORD entries, most;     /* entries of the line, and how many to keep (0: all) */
static volatile UWORD seen_el, seen_fl;
static volatile ULONG seen_disp;

/* -- the clock -- */

static struct Interrupt before, after;
static volatile UWORD el_before;
static volatile WORD ticks, wake_m, wake_2, every, dead;
static volatile ULONG irqs, irqs_then;  /* vertical blank interrupts, not all of them are ticks */
static volatile WORD disturbed, retries;    /* one came in between; so the line is measured again */

static ULONG server_before(void)
{
    el_before = SysBase->Elapsed;
    irqs++;
    return 0;
}

static ULONG server_after(void)
{
    if (SysBase->Elapsed == el_before) {
        if (++dead == 2000)             /* nobody counts: do not wait for ever */
            Signal(m, SIG_M);
        return 0;
    }
    dead = 0;
    ticks++;
    if (ticks == wake_2 || (every && ticks % every == 0))
        Signal(&task[2], SIG);
    if (ticks == wake_m)
        Signal(m, SIG_M);
    return 0;
}

static void server(struct Interrupt *s, BYTE pri, ULONG (*code)(void))
{
    s->is_Node.ln_Type = NT_INTERRUPT;
    s->is_Node.ln_Pri = pri;
    s->is_Node.ln_Name = (char *)"turns";
    s->is_Code = (void (*)())code;
    AddIntServer(INTB_VERTB, s);
}

/* main sleeps for n ticks */
static void sleep_ticks(WORD n)
{
    Disable();
    wake_m = ticks + n;
    Enable();
    Wait(SIG_M);
}

/* busy for some milliseconds, also with interrupts off (at most about 80) */
static void burn(ULONG ms)
{
    struct EClockVal a, b;
    ULONG per_ms = ReadEClock(&a) / 1000;

    do
        ReadEClock(&b);
    while (b.ev_lo - a.ev_lo < ms * per_ms);
}

/* -- the log (interrupts are off) -- */

static void put(char c)
{
    if (len < (WORD)sizeof(line) - 1)
        line[len++] = c;
}

static void state(WORD me, UWORD el, UWORD fl, ULONG disp, char mark)
{
    BOOL again = owner == me && disp != seen_disp, other = owner != me;

    if (most) {
        if (++entries > most)
            return;
        if (entries == most)
            disturbed = irqs != irqs_then;
    }
    if (other) {
        put(' ');
        put((char)('0' + me));
        put(':');
    } else if (again)
        put('|');
    if (mark)
        put(mark);
    if (other || again || el != seen_el || fl != seen_fl) {
        put(el > 9 ? '+' : (char)('0' + el));
        if (fl & FL_OVER)
            put('q');
        if (fl & FL_LOOK)
            put('s');
    }
    owner = me;
    seen_el = el;
    seen_fl = fl;
    seen_disp = disp;
}

static void look(WORD me, char mark)
{
    UWORD el, fl;
    ULONG disp;

    Disable();
    el = SysBase->Elapsed;
    fl = SysBase->SysFlags & (FL_OVER | FL_LOOK);
    disp = SysBase->DispCount;
    if (mark || owner != me || el != seen_el || fl != seen_fl || disp != seen_disp)
        state(me, el, fl, disp, mark);
    Enable();
}

/* -- the tasks -- */

static void busy(WORD me)
{
    volatile UWORD *el = &SysBase->Elapsed, *fl = &SysBase->SysFlags;

    /* look() turns the interrupts off, so only when there is something to see */
    while (run)
        if (owner != me || *el != seen_el || (*fl & (FL_OVER | FL_LOOK)) != seen_fl || SysBase->DispCount != seen_disp)
            look(me, 0);
    Wait(0);
}

static void busy0(void) { busy(0); }
static void busy1(void) { busy(1); }
static void busy2(void) { busy(2); }

/* waits for a signal, then is busy */
static void late2(void)
{
    Wait(SIG);
    busy(2);
}

static void late1(void)
{
    Wait(SIG);
    busy(1);
}

/* the first thing it does, before any Enable() of its own */
static void first2(void)
{
    Forbid();
    Disable();
    Signal(&task[1], SIG);
    Permit();
    Enable();
    look(2, 'b');
    busy(2);
}

/* is there for a moment at each signal */
static void nap2(void)
{
    for (;;) {
        Wait(SIG);
        look(2, 0);
    }
}

static void start(WORD i, void (*code)(void), BYTE pri)
{
    struct Task *t = &task[i];

    memset(t, 0, sizeof(*t));
    t->tc_Node.ln_Type = NT_TASK;
    t->tc_Node.ln_Pri = pri;
    t->tc_Node.ln_Name = (char *)"turns";
    t->tc_SPLower = stack[i];
    t->tc_SPUpper = t->tc_SPReg = stack[i] + sizeof(stack[i]);
    NewList(&t->tc_MemEntry);
    AddTask(t, (APTR)code, NULL);
}

/* the task has already run up to its Wait(), and has this priority then */
static void start_waiting(WORD i, void (*code)(void), BYTE pri)
{
    start(i, code, PRI + 5);
    SetTaskPri(m, PRI + 2);             /* let it */
    SetTaskPri(m, PRI + 10);
    SetTaskPri(&task[i], pri);
}

static void begin(void)
{
    len = 0;
    owner = -1;
    entries = most = disturbed = 0;
    run = 1;
    wake_2 = every = 0;
    SetSignal(0, SIG_M);
    sleep_ticks(1);
    Disable();
    ticks = 0;
    Enable();
}

/* let them work for n ticks; tasks: a bit for each one that exists */
static void stop(WORD n, WORD tasks)
{
    WORD i;

    sleep_ticks(n);
    every = wake_2 = 0;
    for (i = 0; i < TASKS; i++)
        if (tasks & (1 << i))
            RemTask(&task[i]);
    run = 0;
    line[len] = 0;
}

static void show(const char *name)
{
    probe_s(name);
    probe_ch(':');
    probe_s(line);
    probe_ch('\n');
}

static void finish(const char *name, WORD n, WORD tasks)
{
    stop(n, tasks);
    show(name);
}

/* is the line to be measured again?  A few times are enough, each is a millisecond later */
static BOOL once_more(void)
{
    if (disturbed && retries < 5) {
        retries++;
        return TRUE;
    }
    retries = 0;
    return FALSE;
}

/* -- task 0 does something in its turn -- */

enum { NOTHING, SIGNAL2, PRI2, PRI1, PRI0, WAIT_THERE, FORBID, FORBID_NEST, FORBID_WAIT, FORBID_SIGNAL, FORBID_IRQ,
       FORBID_PRI0, DISABLE, DISABLE_SIGNAL, DISABLE_FORBID, FORBID_DISABLE, FORBID_OVER_DISABLE, ADD2, ELAPSED,
       FLAGS, FORBID_FLAGS, DISABLE_WAIT, FLAGS_SIGNAL };

static volatile WORD act, arg;

static void till(WORD t)
{
    while (ticks < t)
        ;
    if (retries)
        burn(retries);                  /* at another moment */
    irqs_then = irqs;
}

/* what is to see until then, for a task that has forbidden the others */
static void watch(WORD t)
{
    while (ticks < t)
        look(0, 0);
    look(0, 0);
}

static void actor(void)
{
    look(0, 0);
    till(1);
    look(0, 'a');
    switch (act) {
    case SIGNAL2:       Signal(&task[2], SIG); break;
    case PRI2:          SetTaskPri(&task[2], arg); break;
    case PRI1:          SetTaskPri(&task[1], arg); break;
    case PRI0:          SetTaskPri(&task[0], arg); break;
    case WAIT_THERE:    SetSignal(SIG_SELF, SIG_SELF); Wait(SIG_SELF); break;
    case FORBID:        Forbid(); watch(arg); look(0, 'f'); Permit(); break;
    case FORBID_NEST:   Forbid(); till(arg); look(0, 'f'); Forbid(); Permit(); look(0, 'g'); Permit(); break;
    case FORBID_WAIT:   Forbid(); till(arg); look(0, 'f'); Wait(SIG_SELF); break;
    case FORBID_SIGNAL: Forbid(); Signal(&task[2], SIG); look(0, 'f'); Permit(); break;
    case FORBID_IRQ:    Forbid(); wake_2 = 2; till(2); look(0, 'f'); Permit(); break;
    case FORBID_PRI0:   Forbid(); SetTaskPri(&task[0], arg); look(0, 'f'); Permit(); break;
    case DISABLE:       Disable(); burn(arg); Enable(); burn(2); break;
    case DISABLE_SIGNAL: Disable(); Signal(&task[2], SIG); look(0, 'f'); Enable(); break;
    case DISABLE_FORBID: Disable(); Forbid(); Signal(&task[2], SIG); Enable(); look(0, 'f'); Permit(); break;
    case FORBID_DISABLE: Forbid(); Disable(); Signal(&task[2], SIG); Permit(); Enable(); break;
    case FORBID_OVER_DISABLE: Forbid(); till(arg); Disable(); Permit(); Enable(); break;
    case ADD2:          start(2, busy2, arg); break;
    case ELAPSED:       SysBase->Elapsed = arg; break;
    case FLAGS:         SysBase->SysFlags |= (UWORD)arg << 8; break;
    /* a switch is due at Enable(), but Wait() gives up the CPU first */
    case DISABLE_WAIT:  Disable(); start(2, first2, arg); Wait(SIG_SELF); break;
    case FLAGS_SIGNAL:  Disable(); SysBase->SysFlags |= FL_LOOK; Enable(); Signal(&task[2], SIG); break;
    case FORBID_FLAGS:  Forbid(); SysBase->SysFlags |= (UWORD)arg << 8; Permit(); break;
    }
    look(0, 'b');
    busy(0);
}

/* pri2: task 2 is waiting, of that priority; 0: it is as busy as task 1; -1: there is none */
static void does(const char *name, WORD what, WORD with, WORD pri2, WORD n)
{
    do {
        begin();
        act = what;
        arg = with;
        if (what == FORBID_WAIT)
            most = 4;
        if (what == FORBID_DISABLE || what == FORBID_OVER_DISABLE || what == FLAGS_SIGNAL)
            most = 3;
        if (pri2 > 0)
            start_waiting(2, late2, pri2);
        start(0, actor, PRI);
        start(1, busy1, PRI);
        if (!pri2)
            start(2, busy2, PRI);
        stop(n, pri2 < 0 && what != ADD2 ? 3 : 7);
    } while (once_more());
    show(name);
}

/* -- nobody else is ready -- */

static volatile WORD lonely;            /* seen */

static void alone(void)
{
    BOOL empty = TRUE;
    ULONG disp;
    UWORD el, now;

    Disable();
    disp = SysBase->DispCount;
    el = SysBase->Elapsed = 1;          /* a short turn: soon somebody is ready */
    Enable();
    while (run) {
        Disable();
        now = SysBase->Elapsed;
        if (SysBase->TaskReady.lh_Head->ln_Succ || SysBase->DispCount != disp)
            empty = FALSE;
        if (now > el) {                 /* the turn is over */
            if (empty) {
                len = 0;
                owner = 0;
                seen_disp = disp;
                seen_el = 0;
                state(0, now, SysBase->SysFlags & (FL_OVER | FL_LOOK), disp, 0);
                line[len] = 0;
                lonely = 1;
            }
            Enable();
            break;
        }
        el = now;
        Enable();
    }
    Forbid();
    Signal(m, SIG_M);
    Wait(0);
}

int main(void)
{
    static struct timerequest tr;
    struct timeval t0, t1;
    static char forbid[] = "Forbid() until tick 0, Permit()";
    WORD i;

    if (OpenDevice((STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;
    m = FindTask(NULL);
    SetTaskPri(m, PRI + 10);
    server(&before, 1, server_before);
    server(&after, -1, server_after);
    P_LONG("Quantum", SysBase->Quantum);

    P_SECTION("busy tasks");
    begin();
    start(0, busy0, PRI);
    start(1, busy1, PRI);
    finish("two", 18, 3);
    begin();
    start(0, busy0, PRI);
    start(1, busy1, PRI);
    start(2, busy2, PRI);
    finish("three", 26, 7);
    begin();
    start(0, busy0, PRI);
    start(1, busy1, PRI - 1);
    finish("the other one is lower", 10, 3);
    begin();
    start(0, busy0, PRI);
    start(1, busy1, PRI);
    sleep_ticks(4);
    GetSysTime(&t0);
    sleep_ticks(32);
    GetSysTime(&t1);
    SubTime(&t1, &t0);
    finish("two, again", 1, 3);
    P_LONG("milliseconds of 8 turns", (t1.tv_secs * 1000 + t1.tv_micro / 1000 + 5) / 10 * 10);

    P_SECTION("a third task, of a higher priority, is there for a moment");
    for (i = 1; i <= 5; i++) {
        static char name[] = "every 0 ticks";

        begin();
        start_waiting(2, nap2, PRI + 1);
        start(0, busy0, PRI);
        start(1, busy1, PRI);
        every = i;
        name[6] = (char)('0' + i);
        finish(name, 17, 7);
    }

    P_SECTION("in the turn of task 0");
    does("nothing", NOTHING, 0, 0, 14);
    does("Signal() a waiting one, same priority", SIGNAL2, 0, PRI, 10);
    does("Signal() a waiting one, higher", SIGNAL2, 0, PRI + 1, 7);
    does("SetTaskPri() self, same", PRI0, PRI, 0, 10);
    does("SetTaskPri() self, higher", PRI0, PRI + 1, 0, 10);
    does("SetTaskPri() self, lower", PRI0, PRI - 1, 0, 14);
    does("SetTaskPri() a ready one, same", PRI1, PRI, 0, 14);
    does("SetTaskPri() a ready one, higher", PRI1, PRI + 1, 0, 7);
    does("SetTaskPri() a ready one, lower", PRI1, PRI - 1, 0, 14);
    does("SetTaskPri() a waiting one, higher", PRI2, PRI + 1, PRI - 1, 6);
    does("AddTask(), same", ADD2, PRI, -1, 14);
    does("AddTask(), higher", ADD2, PRI + 1, -1, 7);
    does("AddTask(), lower", ADD2, PRI - 1, -1, 10);
    does("Wait() for a signal that is there", WAIT_THERE, 0, 0, 10);
    does("Elapsed = 1", ELAPSED, 1, -1, 8);
    does("Elapsed = 6", ELAPSED, 6, -1, 12);

    P_SECTION("Forbid() and Disable()");
    for (i = 2; i <= 9; i++) {
        forbid[20] = (char)('0' + i);
        does(forbid, FORBID, i, -1, i + 6);
    }
    does("nested Forbid() to tick 5", FORBID_NEST, 5, -1, 11);
    does("Forbid() to tick 5, Wait()", FORBID_WAIT, 5, -1, 8);
    does("Forbid(), Signal() same", FORBID_SIGNAL, 0, PRI, 10);
    does("Forbid(), Signal() higher", FORBID_SIGNAL, 0, PRI + 1, 7);
    does("Forbid(), an interrupt signals same", FORBID_IRQ, 0, PRI, 10);
    does("Forbid(), an interrupt signals higher", FORBID_IRQ, 0, PRI + 1, 7);
    does("Forbid(), SetTaskPri() self lower", FORBID_PRI0, PRI - 1, -1, 7);
    does("Disable() for 50 ms", DISABLE, 50, -1, 8);
    does("Disable(), Signal() same", DISABLE_SIGNAL, 0, PRI, 10);
    does("Disable(), Signal() higher", DISABLE_SIGNAL, 0, PRI + 1, 7);
    does("Disable() Forbid() Signal() higher Enable() Permit()", DISABLE_FORBID, 0, PRI + 1, 7);
    /* Enable() does not look, the next interrupt does */
    does("Forbid() Disable() Signal() higher Permit() Enable()", FORBID_DISABLE, 0, PRI + 1, 7);
    does("Forbid() to tick 5, Disable() Permit() Enable()", FORBID_OVER_DISABLE, 5, -1, 9);

    do {
        begin();
        act = DISABLE_WAIT;
        arg = PRI + 1;
        most = 4;
        start_waiting(1, late1, PRI + 3);
        start(0, actor, PRI);
        stop(7, 7);
    } while (once_more());
    show("Disable() AddTask() higher Wait(), that one: Forbid() Disable() Signal() higher Permit() Enable()");

    P_SECTION("SysFlags and Quantum are what counts");
    does("bit 14, Permit()", FORBID_FLAGS, FL_OVER >> 8, -1, 6);
    does("bit 15, Permit()", FORBID_FLAGS, FL_LOOK >> 8, -1, 6);
    does("bits 14 and 15, Permit()", FORBID_FLAGS, (FL_OVER | FL_LOOK) >> 8, -1, 6);
    does("bit 15, Signal() higher", FLAGS_SIGNAL, 0, PRI + 1, 6);
    does("bit 14", FLAGS, FL_OVER >> 8, -1, 6);
    SysBase->Quantum = 2;
    does("Quantum = 2", NOTHING, 0, 0, 9);
    SysBase->Quantum = 7;
    does("Quantum = 7", NOTHING, 0, -1, 18);
    SysBase->Quantum = 0;
    does("Quantum = 0", NOTHING, 0, 0, 12);
    SysBase->Quantum = 4;
    does("Elapsed = 0", ELAPSED, 0, -1, 12);

    P_SECTION("no other task is ready");
    for (i = 0; i < 100 && !lonely; i++) {
        SetTaskPri(m, -5);              /* it runs again when all others wait */
        Delay(3 + i % 5);               /* input.device has work every 6 frames */
        run = 1;
        SetTaskPri(m, 16);
        start(0, alone, 15);
        SetSignal(0, SIG_M);
        Wait(SIG_M);
        RemTask(&task[0]);
        run = 0;
    }
    probe_s("the turn is over:");
    probe_s(lonely ? line : " not seen");
    probe_ch('\n');

    RemIntServer(INTB_VERTB, &before);
    RemIntServer(INTB_VERTB, &after);
    SetTaskPri(m, 0);
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
