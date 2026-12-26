/*
 * Probe (Phase 279): the CIA interval timers and their interrupts.  Aegis
 * Sonix runs its sequencer and polls its file requester from a CIA-A timer
 * A interrupt (cia.resource's AddICRVector(), the registers written
 * directly); without a running timer it waits for ever.  The E clock of a
 * PAL machine is 709379 Hz, a timer interrupts every latch + 1 ticks.
 * Timing is printed as "within the expected range" only.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/resident.h>
#include <hardware/cia.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

#define CUSTOM ((volatile struct Custom *)0xdff000)

extern struct ExecBase *SysBase;

/* cia.resource takes its base in a6, below the libraries' standard vectors */
static struct Interrupt *add_icr(APTR res, LONG bit, struct Interrupt *i)
{
    register APTR a6 __asm("a6") = res;
    register LONG d0 __asm("d0") = bit;
    register struct Interrupt *a1 __asm("a1") = i;
    __asm volatile ("jsr -6(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
    return (struct Interrupt *)d0;
}

static void rem_icr(APTR res, LONG bit, struct Interrupt *i)
{
    register APTR a6 __asm("a6") = res;
    register LONG d0 __asm("d0") = bit;
    register struct Interrupt *a1 __asm("a1") = i;
    __asm volatile ("jsr -12(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
}

static LONG able_icr(APTR res, LONG mask)
{
    register APTR a6 __asm("a6") = res;
    register LONG d0 __asm("d0") = mask;
    __asm volatile ("jsr -18(a6)" : "+r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return d0 & 0xff;
}

static LONG set_icr(APTR res, LONG mask)
{
    register APTR a6 __asm("a6") = res;
    register LONG d0 __asm("d0") = mask;
    __asm volatile ("jsr -24(a6)" : "+r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return d0 & 0xff;
}

struct count {
    volatile ULONG hits;
    struct Task *task;
    ULONG sig;
};

static void handler(register struct count *c __asm("a1"))
{
    c->hits++;
    if (c->task)
        Signal(c->task, c->sig);
}

struct timer {
    const char *name;
    const char *res;
    int bit;
    volatile UBYTE *lo, *hi, *cr;
};

#define A(r) ((volatile UBYTE *)(0xbfe001 + (r) * 0x100))
#define B(r) ((volatile UBYTE *)(0xbfd000 + (r) * 0x100))

static const struct timer timers[4] = {
    { "CIA-A timer A", "ciaa.resource", 0, A(4), A(5), A(14) },
    { "CIA-A timer B", "ciaa.resource", 1, A(6), A(7), A(15) },
    { "CIA-B timer A", "ciab.resource", 0, B(4), B(5), B(14) },
    { "CIA-B timer B", "ciab.resource", 1, B(6), B(7), B(15) },
};

static void set_latch(const struct timer *t, UWORD v)
{
    *t->lo = (UBYTE)v;
    *t->hi = (UBYTE)(v >> 8);
}

static UWORD counter(const struct timer *t)
{
    UBYTE hi, lo;
    do {
        hi = *t->hi;
        lo = *t->lo;
    } while (hi != *t->hi);
    return (UWORD)((hi << 8) | lo);
}


/* the hardware's control register: START, RUNMODE and INMODE bits only */
#define CR(t) (*(t)->cr & (CIACRAF_START | CIACRAF_RUNMODE | CIACRAF_LOAD))

static void try(const struct timer *t)
{
    APTR res = OpenResource((STRPTR)t->res);
    struct Interrupt irq;
    struct count c;
    ULONG n;
    UWORD a, b;
    LONG i, m = 1 << t->bit;

    P_SECTION(t->name);
    c.hits = 0;
    c.task = NULL;
    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Pri = 0;
    irq.is_Node.ln_Name = (char *)"probe-cia";
    irq.is_Data = &c;
    irq.is_Code = (VOID (*)())handler;
    if (add_icr(res, t->bit, &irq)) {
        probe_s("owned by the system\n");
        return;
    }
    probe_s("free\n");

    /* stopped: writing the high byte loads the counter */
    *t->cr = 0;
    set_latch(t, 0x4321);
    P_HEX("counter of the stopped timer", counter(t));
    P_HEX("control register, stopped", CR(t));

    /* continuous, 100 Hz */
    set_latch(t, 7093);
    c.hits = 0;
    *t->cr = CIACRAF_START | CIACRAF_LOAD;
    P_HEX("control register, running", CR(t));
    Delay(50);
    n = c.hits;
    P_BOOL("continuous: 97..103 interrupts in a second", n >= 97 && n <= 103);
    a = counter(t);
    P_BOOL("the counter is not above the latch", a <= 7093);

    /* a new latch counts from the next underflow on */
    set_latch(t, 14187);
    c.hits = 0;
    Delay(50);
    n = c.hits;
    P_BOOL("half as fast: 48..53 interrupts", n >= 48 && n <= 53);

    /* the interrupt comes in the middle of a busy loop, not at the frame */
    set_latch(t, 709);
    *t->cr = CIACRAF_START | CIACRAF_LOAD;
    {
        ULONG seen = 0, last = 0;
        WORD line, prev = 0, tops = 0;
        while (tops < 2) {      /* from the top of a frame to the next */
            line = (WORD)((*(volatile ULONG *)0xdff004 >> 8) & 0x1ff);
            if (line < prev && ++tops == 1)
                last = c.hits;
            prev = line;
            if (tops == 1 && c.hits != last) {
                last = c.hits;
                seen++;
            }
        }
        P_BOOL("1000 Hz: 12 or more seen by a busy loop in one frame", seen >= 12);
    }

    /* held back by Disable(), one is delivered at Enable() */
    Disable();
    c.hits = 0;
    for (i = 0; i < 3; i++) {
        a = counter(t);
        do {
            b = a;
            a = counter(t);
        } while (a <= b);
    }
    *t->cr = 0;
    n = c.hits;
    Enable();
    a = (UWORD)c.hits;
    P_LONG("interrupts while disabled", n);
    P_LONG("after Enable()", a);

    /* AbleICR() off: the request stays readable, SetICR(0) shows it */
    P_BOOL("AbleICR(0) shows the bit", able_icr(res, 0) & m);
    able_icr(res, m);
    P_BOOL("off after AbleICR(bit)", !(able_icr(res, 0) & m));
    set_icr(res, m);
    c.hits = 0;
    *t->cr = CIACRAF_START | CIACRAF_LOAD;
    Delay(2);
    P_LONG("interrupts with the bit off", c.hits);
    *t->cr = 0;
    P_BOOL("SetICR(0) reports the request", set_icr(res, 0) & m);
    P_BOOL("and again", set_icr(res, 0) & m);
    P_BOOL("SetICR(bit) returns the old requests", set_icr(res, m) & m);
    P_BOOL("cleared", !(set_icr(res, 0) & m));
    set_icr(res, 0x80 | m);
    P_LONG("SetICR(0x80 | bit) with the bit off: interrupts", c.hits);
    able_icr(res, 0x80 | m);
    P_LONG("after AbleICR(0x80 | bit)", c.hits);
    set_icr(res, 0x80 | m);
    P_LONG("SetICR(0x80 | bit) with the bit on", c.hits);

    /* one-shot: starts with the high byte, stops by itself, reloads */
    c.hits = 0;
    *t->cr = CIACRAF_RUNMODE;
    set_latch(t, 3000);
    P_HEX("one-shot: started by the high byte", CR(t));
    Delay(3);
    P_LONG("one-shot interrupts", c.hits);
    P_HEX("one-shot: control register after", CR(t));
    P_LONG("one-shot: counter after", counter(t));
    *t->cr = CIACRAF_RUNMODE | CIACRAF_START;
    Delay(3);
    P_LONG("started again by the control register", c.hits);

    /* the high byte also starts a running one again, from the new latch */
    *t->cr = CIACRAF_RUNMODE;
    Disable();
    set_latch(t, 60000);
    set_latch(t, 3000);
    a = counter(t);
    n = CR(t);
    Enable();
    P_BOOL("one-shot, running: the high byte loads the counter", a <= 3000);
    P_HEX("one-shot, running: control register", n);
    *t->cr = 0;
    set_latch(t, 60000);
    *t->cr = CIACRAF_START;
    Disable();
    set_latch(t, 3000);
    a = counter(t);
    Enable();
    P_BOOL("continuous, running: it does not", a > 3000);
    *t->cr = 0;

    /* the handler wakes a waiting task */
    c.task = FindTask(NULL);
    c.sig = SIGBREAKF_CTRL_F;
    SetSignal(0, SIGBREAKF_CTRL_F);
    *t->cr = 0;
    set_latch(t, 20000);
    *t->cr = CIACRAF_START;
    for (i = 0; i < 5; i++)
        Wait(SIGBREAKF_CTRL_F);
    P_LONG("woken by the handler", i);
    c.task = NULL;

    *t->cr = 0;
    P_BOOL("the owner is reported", add_icr(res, t->bit, &irq) == &irq);
    rem_icr(res, t->bit, &irq);
    if (t != &timers[0])    /* CIA-A timer A stays on (Phase 284) */
        P_BOOL("RemICRVector() switches the bit off", !(able_icr(res, 0) & m));
    c.hits = 0;
    set_latch(t, 709);
    *t->cr = CIACRAF_START;
    Delay(2);
    *t->cr = 0;
    P_LONG("interrupts after RemICRVector()", c.hits);
    set_icr(res, m);
}

/* timer B counting the underflows of timer A, when both are free */
static void chain(int cia)
{
    const struct timer *ta = &timers[cia * 2], *tb = ta + 1;
    APTR res = OpenResource((STRPTR)ta->res);
    struct Interrupt ia, ib;
    struct count ca, cb;

    P_SECTION(cia ? "CIA-B: B counts A" : "CIA-A: B counts A");
    ca.hits = cb.hits = 0;
    ca.task = cb.task = NULL;
    ia.is_Node.ln_Type = ib.is_Node.ln_Type = NT_INTERRUPT;
    ia.is_Node.ln_Pri = ib.is_Node.ln_Pri = 0;
    ia.is_Node.ln_Name = ib.is_Node.ln_Name = (char *)"probe-cia";
    ia.is_Data = &ca;
    ib.is_Data = &cb;
    ia.is_Code = ib.is_Code = (VOID (*)())handler;
    if (add_icr(res, 0, &ia)) {
        probe_s("timer A is not free\n");
        return;
    }
    if (add_icr(res, 1, &ib)) {
        probe_s("timer B is not free\n");
        rem_icr(res, 0, &ia);
        return;
    }
    *ta->cr = 0;
    *tb->cr = 0;
    set_latch(ta, 7093);
    set_latch(tb, 4);
    *tb->cr = CIACRBF_START | CIACRBF_LOAD | CIACRBF_INMODE1;
    *ta->cr = CIACRAF_START | CIACRAF_LOAD;
    Delay(50);
    *ta->cr = 0;
    P_BOOL("A: 97..103 interrupts", ca.hits >= 97 && ca.hits <= 103);
    P_BOOL("B: 19..21 interrupts (every fifth)", cb.hits >= 19 && cb.hits <= 21);
    *tb->cr = 0;
    rem_icr(res, 1, &ib);
    rem_icr(res, 0, &ia);
}

/* who has the five interrupts of a CIA in a running system */
static void owners(const char *name)
{
    static const char *bits[5] = { "timer A", "timer B", "alarm", "serial", "flag" };
    APTR res = OpenResource((STRPTR)name);
    struct Interrupt irq, *o;
    struct count c;
    int i;

    P_SECTION(name);
    c.hits = 0;
    c.task = NULL;
    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Pri = 0;
    irq.is_Node.ln_Name = (char *)"probe-cia";
    irq.is_Data = &c;
    irq.is_Code = (VOID (*)())handler;
    for (i = 0; i < 5; i++) {
        o = add_icr(res, i, &irq);
        if (!o)
            rem_icr(res, i, &irq);
        P_STR(bits[i], o ? o->is_Node.ln_Name : "(free)");
    }
}

int main(void)
{
    int i;

    owners("ciaa.resource");
    owners("ciab.resource");
    for (i = 0; i < 4; i++)
        try(&timers[i]);
    chain(0);
    chain(1);
    P_BOOL("INTENA: CIA-A's level (PORTS)", CUSTOM->intenar & INTF_PORTS);
    P_BOOL("INTENA: CIA-B's level (EXTER)", CUSTOM->intenar & INTF_EXTER);
    return 0;
}
