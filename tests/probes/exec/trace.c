/*
 * Probe (Task S12j): the trace bits of the status register.  With T1 set each
 * instruction ends with exception 9, which comes to the task's tc_TrapCode; this
 * is how a debugger makes single steps.  Printed is each exception: its number, how
 * far behind the first instruction the program counter is, the format and vector of
 * the frame, and the trace bits that are saved.  Of calls of exec only that they
 * return and were traced, in user mode and for this task alone, and that the bit is
 * still set: also when another task runs meanwhile, a new process starts (without
 * the bit), or an exception for a signal comes.  How a traced process ends is in
 * exec/taskend.
 *
 * Left out: the address in the frame (the reference's emulated 68040 has the next
 * instruction's there, the manual says the one that was traced), and a TRAP with T1
 * set, whose trace exception comes in supervisor mode and ends the reference.  With
 * T0 (changes of flow) NOP and DBcc are left out: the two emulated processors
 * do not agree about them.
 */
#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define MAX_LOG 40
struct Entry { ULONG number, pc; UWORD sr, format; };
struct Entry g_log[MAX_LOG + 1] = {{0}};
struct Entry *g_next = g_log, *g_end = g_log + MAX_LOG;
ULONG g_count = 0;
ULONG g_data = 0;

extern void trap_code(void);
extern void call_trap(void);
extern void straight(void), flow(void), privileged(void);
extern void trace_on(void), trace_off(void);
extern ULONG trace_bits(void);
extern UBYTE straight_at[], flow_at[], privileged_at[];

/* Supervisor() with the function that sets or clears trace bits in the frame.  The
 * instruction behind the jsr is the first with the new bits. */
#define TRACE_ON(bits) "       lea     8f,a5\n       jsr     -30(a6)\n       bra.s   9f\n" \
                       "8:     or.w    #" bits ",(sp)\n       rte\n9:\n"
#define TRACE_OFF      "       lea     8f,a5\n       jsr     -30(a6)\n       bra.s   9f\n" \
                       "8:     and.w   #0x3fff,(sp)\n       rte\n9:\n"
#define BEGIN(name)    "       .even\n       .globl  _" name ", _" name "_at\n_" name ":\n" \
                       "       movem.l d2-d7/a2-a6,-(sp)\n       move.l  4.w,a6\n"
#define END            "       movem.l (sp)+,d2-d7/a2-a6\n       rts\n"

__asm__(
"       .text                                                                   \n"
"       .even                                                                   \n"
"       .globl  _trap_code                                                      \n"
"_trap_code:                            | number, frame                         \n"
"       movem.l d0/a0,-(sp)                                                     \n"
"       addq.l  #1,_g_count                                                     \n"
"       move.l  _g_next,a0                                                      \n"
"       cmp.l   _g_end,a0                                                       \n"
"       bcc.s   1f                                                              \n"
"       move.l  8(sp),(a0)+                                                     \n"
"       move.l  14(sp),(a0)+                                                    \n"
"       move.w  12(sp),(a0)+                                                    \n"
"       move.w  18(sp),(a0)+                                                    \n"
"       move.l  a0,_g_next                                                      \n"
"1:     cmp.l   #8,8(sp)                | go on behind a move from sr           \n"
"       bne.s   2f                                                              \n"
"       addq.l  #2,14(sp)                                                       \n"
"2:     movem.l (sp)+,d0/a0                                                     \n"
"       addq.l  #4,sp                                                           \n"
"       rte                                                                     \n"
BEGIN("straight") TRACE_ON("0x8000")
"_straight_at:                                                                  \n"
"       moveq   #3,d0                                                           \n"
"       add.l   d0,d1                                                           \n"
"       move.l  d1,_g_data                                                      \n"
"       bsr.s   3f                                                              \n"
"       nop                                                                     \n"
"       bra.s   4f                                                              \n"
"3:     dbra    d0,3b                                                           \n"
"       rts                                                                     \n"
"4:                                                                             \n"
TRACE_OFF END
BEGIN("flow") TRACE_ON("0x4000")
"_flow_at:                                                                      \n"
"       moveq   #1,d0                                                           \n"
"       add.l   d0,d1                                                           \n"
"       bsr.s   3f                                                              \n"
"       tst.w   d0                                                              \n"
"       bra.s   4f                                                              \n"
"3:     tst.w   d0                                                              \n"
"       beq.s   4f                      | not taken                             \n"
"       rts                                                                     \n"
"4:                                                                             \n"
TRACE_OFF END
BEGIN("privileged") TRACE_ON("0x8000")
"_privileged_at:                                                                \n"
"       nop                                                                     \n"
"       move.w  sr,d0                                                           \n"
"       nop                                                                     \n"
TRACE_OFF END
/* for calls from C: the bit set and cleared, and what is set now */
BEGIN("trace_on") TRACE_ON("0x8000") END
BEGIN("trace_off") TRACE_OFF END
BEGIN("trace_bits")
"       lea     8f,a5                                                           \n"
"       jsr     -30(a6)                                                         \n"
"       bra.s   9f                                                              \n"
"8:     moveq   #0,d0                                                           \n"
"       move.w  (sp),d0                                                         \n"
"       rol.w   #2,d0                                                           \n"
"       and.w   #3,d0                                                           \n"
"       rte                                                                     \n"
"9:                                                                             \n" END
"       .globl  _call_trap                                                      \n"
"_call_trap:                                                                    \n"
"       addq.l  #1,_g_count                                                     \n"
"       btst    #5,4(sp)                                                        \n"
"       beq.s   1f                                                              \n"
"       addq.l  #1,_g_super                                                     \n"
"1:     move.l  a0,-(sp)                                                        \n"
"       move.l  4.w,a0                                                          \n"
"       move.l  276(a0),a0              | ThisTask                              \n"
"       cmp.l   _g_me,a0                                                        \n"
"       beq.s   2f                                                              \n"
"       addq.l  #1,_g_other                                                     \n"
"2:     move.l  (sp)+,a0                                                        \n"
"       addq.l  #4,sp                                                           \n"
"       rte                                                                     \n"
);

struct Task *g_me = NULL;
ULONG g_super = 0, g_other = 0, g_child = 9, g_exceptions = 0;

static void child(void)
{
    g_child = trace_bits();
    Forbid();
    Signal(g_me, SIGBREAKF_CTRL_E);
}

static ULONG except_code(void)
{
    g_exceptions++;
    return 0;
}

static void begin(const char *what)
{
    P_SECTION(what);
    probe_flush();
    g_count = g_super = g_other = 0;
    trace_on();
}

static void end(void)
{
    ULONG bits = trace_bits();

    trace_off();
    P_BOOL("traced", g_count > 5);
    P_LONG("in supervisor mode", (LONG)g_super);
    P_LONG("with another task running", (LONG)g_other);
    P_LONG("trace afterwards", (LONG)bits);
}

static void offset(ULONG at, const UBYTE *from)
{
    LONG d = (LONG)(at - (ULONG)from);

    if (d > 200 || d < -200)
        probe_s("elsewhere");
    else
        probe_dec(d);
}

static void run(const char *what, void (*f)(void), const UBYTE *from)
{
    struct Entry *e;

    P_SECTION(what);
    g_next = g_log;
    g_count = 0;
    f();
    for (e = g_log; e < g_next; e++)
    {
        probe_dec((LONG)e->number);
        probe_s(": pc "); offset(e->pc, from);
        probe_s(", format "); probe_dec(e->format >> 12);
        probe_s("/"); probe_dec((e->format & 0xfff) >> 2);
        probe_s(", trace "); probe_dec(e->sr >> 14);
        probe_ch('\n');
    }
}

int main(void)
{
    struct Task *me = FindTask(NULL);
    APTR old = me->tc_TrapCode, old_except = me->tc_ExceptCode;

    g_me = me;
    me->tc_TrapCode = (APTR)trap_code;
    run("each instruction", straight, straight_at);
    run("changes of flow", flow, flow_at);
    run("privileged instruction", privileged, privileged_at);
    SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C);
    me->tc_TrapCode = (APTR)call_trap;
    begin("Wait() for a signal that is there");
    Wait(SIGBREAKF_CTRL_C);
    end();
    begin("Delay()");
    Delay(3);
    end();
    begin("Disable(), Forbid()");
    Disable();
    Enable();
    Forbid();
    Permit();
    end();
    begin("a new process");
    CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"probe child", TAG_DONE);
    Wait(SIGBREAKF_CTRL_E);
    end();
    P_LONG("trace in the new process", (LONG)g_child);
    me->tc_ExceptCode = (APTR)except_code;
    SetExcept(SIGBREAKF_CTRL_D, SIGBREAKF_CTRL_D);
    begin("an exception for a signal");
    Signal(me, SIGBREAKF_CTRL_D);
    end();
    P_LONG("exceptions", (LONG)g_exceptions);
    SetExcept(0, SIGBREAKF_CTRL_D);
    me->tc_ExceptCode = old_except;
    me->tc_TrapCode = old;
    return 0;
}
