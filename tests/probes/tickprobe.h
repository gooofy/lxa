/*
 * tickprobe.h - for the probes about IntuiTicks (intuition/tickrate and
 * intuition/tickheld): the windows of holdprobe.h, a gadget of a class of its
 * own, and an input handler above Intuition that logs input.device's
 * IECLASS_TIMER events.
 *
 * show() prints a line of timer events, each as the frames since the one before
 * it (by their times), with what followed from it: "a" or "b", a tick for that
 * window with the event's time; "g", GM_HANDLEINPUT of the gadget with the
 * event's time.
 */
#ifndef LXA_TICKPROBE_H
#define LXA_TICKPROBE_H
#include <exec/interrupts.h>
#include <devices/timer.h>
#include <clib/timer_protos.h>
#include <inline/timer.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include "holdprobe.h"

#define NLOG 64

struct Device *TimerBase;

/* Milliseconds.  Frames are measured by the clock: lxa's test harness makes more
 * VBlank interrupts than there are frames. */
static LONG now(void)
{
    struct timeval tv;

    GetSysTime(&tv);
    return (tv.tv_secs % 10000) * 1000 + tv.tv_micro / 1000;
}

/* t is some milliseconds after a frame began: has the nth frame after it begun? */
static BOOL gone(LONG t, WORD n)
{
    return now() - t >= n * 20 - 6;
}

/* keep the processor until then */
static void burn(WORD n)
{
    LONG t = now();

    while (n && now() - t <= n * 20)
        ;
}

/* a timer event, and what followed from it */
static struct seen {
    struct timeval time;
    UWORD qual;
    BOOL plain;             /* no code, no subclass, no position */
    BOOL a, b, gad;
} ev[NLOG];
static volatile WORD nev;
static WORD stray;          /* ticks with a time that no event has */
static BOOL badqual;
static volatile WORD swallow, busy;

static struct seen *find(ULONG secs, ULONG micros)
{
    WORD i;

    for (i = 0; i < nev; i++)
        if (ev[i].time.tv_secs == secs && ev[i].time.tv_micro == micros)
            return &ev[i];
    return NULL;
}

__attribute__((used)) struct InputEvent *tr_handler_c(struct InputEvent *list)
{
    struct InputEvent *ie;

    for (ie = list; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_TIMER && nev < NLOG) {
            struct seen *s = &ev[nev];

            s->time = ie->ie_TimeStamp;
            s->qual = ie->ie_Qualifier;
            s->plain = !ie->ie_SubClass && !ie->ie_Code && !ie->ie_X && !ie->ie_Y;
            s->a = s->b = s->gad = FALSE;
            nev++;
        }
    if (list && list->ie_Class == IECLASS_TIMER) {
        burn(busy);
        if (swallow) {
            swallow--;
            return list->ie_NextEvent;
        }
    }
    return list;
}

extern struct InputEvent *tr_handler(void);
__asm(
    "\t.text\n\t.even\n"
    "_tr_handler:\n\t"
    "movem.l d2-d7/a2-a6,-(sp)\n\t"
    "move.l a0,-(sp)\n\t"
    "jsr _tr_handler_c\n\t"
    "addq.l #4,sp\n\t"
    "movem.l (sp)+,d2-d7/a2-a6\n\t"
    "rts\n"
);

/* a gadget that stays active until a key goes down */
static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                      register Msg msg __asm("a1"))
{
    typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                           register Msg msg __asm("a1"));

    switch (msg->MethodID) {
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT: {
        struct InputEvent *ie = ((struct gpInput *)msg)->gpi_IEvent;

        if (ie->ie_Class == IECLASS_TIMER) {
            struct seen *s = find(ie->ie_TimeStamp.tv_secs, ie->ie_TimeStamp.tv_micro);

            if (s)
                s->gad = TRUE;
            else
                stray++;
        }
        return ie->ie_Class == IECLASS_RAWKEY ? GMR_NOREUSE : GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
    case GM_RENDER:
        return 0;
    }
    return ((Entry)cl->cl_Super->cl_Dispatcher.h_Entry)(cl->cl_Super, o, msg);
}

/* an event, and no pause after it */
static void write_event(UBYTE class, UWORD code, UWORD qual)
{
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

/* let n frames pass, answering each tick `late` frames after it came; -1: never */
static void pass(WORD n, WORD late)
{
    LONG start = now(), t;
    struct IntuiMessage *m;
    struct seen *s;
    WORD i;

    while (!gone(start, n)) {
        WaitTOF();
        for (i = 0; i < 2 && late >= 0; i++)
            while ((m = (struct IntuiMessage *)GetMsg((i ? b : w)->UserPort))) {
                if (m->Class == IDCMP_INTUITICKS) {
                    s = find(m->Seconds, m->Micros);
                    if (!s)
                        stray++;
                    else {
                        if (i)
                            s->b = TRUE;
                        else
                            s->a = TRUE;
                        if (m->Qualifier != s->qual)
                            badqual = TRUE;
                    }
                    for (t = now(); late && !gone(t, late);)
                        WaitTOF();
                }
                ReplyMsg((struct Message *)m);
            }
    }
}

/* begin a line two frames after a timer event, with every tick answered */
static void begin(void)
{
    WORD n;

    pass(7, 0);
    nev = 0;
    do {
        n = nev;
        pass(1, 0);
    } while (nev == n);
    pass(2, 0);
    ev[0] = ev[nev - 1];
    nev = 1;
    stray = 0;
}

/* the microseconds between an event and the one before it */
static LONG apart(WORD i)
{
    return (ev[i].time.tv_secs - ev[i - 1].time.tv_secs) * 1000000 +
           (LONG)ev[i].time.tv_micro - (LONG)ev[i - 1].time.tv_micro;
}

static void show(const char *label, WORD count)
{
    WORD i;

    probe_s(label);
    probe_ch(':');
    for (i = 1; i < nev && i <= count; i++) {
        probe_ch(' ');
        probe_dec((apart(i) + 10000) / 20000);
        if (ev[i].a)
            probe_ch('a');
        if (ev[i].b)
            probe_ch('b');
        if (ev[i].gad)
            probe_ch('g');
    }
    if (stray) {
        probe_s(" stray ");
        probe_dec(stray);
    }
    probe_ch('\n');
}

#define TICKS (IDCMP_INTUITICKS | IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_MENUPICK)

static struct Interrupt handler;
static struct timerequest tr;
static struct IClass *cl;
static struct Gadget *cg;

static BOOL tick_init(void)
{
    if (!hold_init() || OpenDevice((STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)&tr, 0))
        return FALSE;
    TimerBase = tr.tr_node.io_Device;
    setup();
    cl = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, 0, 0);
    if (!cl || !w || !b)
        return FALSE;
    cl->cl_Dispatcher.h_Entry = (HOOKFUNC)dispatch;
    cg = NewObject(cl, NULL, GA_Left, 20, GA_Top, 80, GA_Width, 100, GA_Height, 12, TAG_END);
    AddGList(w, cg, -1, 1, NULL);
    ModifyIDCMP(w, TICKS);
    ModifyIDCMP(b, TICKS);
    SetMenuStrip(w, &menu);
    SetTaskPri(FindTask(NULL), 5);

    handler.is_Node.ln_Pri = 100;
    handler.is_Node.ln_Name = (char *)"tickprobe";
    handler.is_Code = (VOID (*)())tr_handler;
    inp->io_Command = IND_ADDHANDLER;
    inp->io_Data = &handler;
    DoIO((struct IORequest *)inp);
    return TRUE;
}

static void tick_exit(void)
{
    P_BOOL("each tick has its event's qualifier", !badqual);
    inp->io_Command = IND_REMHANDLER;
    inp->io_Data = &handler;
    DoIO((struct IORequest *)inp);
    ClearMenuStrip(w);
    RemoveGList(w, cg, 1);
    DisposeObject(cg);
    done();
    FreeClass(cl);
    CloseDevice((struct IORequest *)&tr);
    CloseDevice((struct IORequest *)inp);
}

#endif
