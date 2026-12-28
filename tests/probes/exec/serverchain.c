/*
 * Probe: what ends the chain of a vertical blank's servers, the Z flag or D0.
 * A server of priority 1 returns with one of four combinations; one of
 * priority 0 with the same name runs behind it, or not.
 */
#include <exec/interrupts.h>
#include <exec/execbase.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

volatile WORD first_runs, second_runs;
extern void d0_0_z_set(void), d0_1_z_set(void), d0_0_z_clear(void), d0_1_z_clear(void), second(void);
asm("\t.text\n\t.even\n"
    "_d0_0_z_set:\taddq.w #1,_first_runs\n\tmoveq #0,d0\n\trts\n"
    "_d0_1_z_set:\taddq.w #1,_first_runs\n\tmoveq #0,d1\n\tmovea.l #1,a0\n\texg d0,a0\n\ttst.l d1\n\trts\n"
    "_d0_0_z_clear:\taddq.w #1,_first_runs\n\tmoveq #0,d0\n\tmoveq #1,d1\n\trts\n"
    "_d0_1_z_clear:\taddq.w #1,_first_runs\n\tmoveq #1,d0\n\trts\n"
    "_second:\taddq.w #1,_second_runs\n\tmoveq #0,d0\n\trts\n");

static void test(const char *name, void (*code)(void))
{
    static struct Interrupt a, b;

    a.is_Node.ln_Type = b.is_Node.ln_Type = NT_INTERRUPT;
    a.is_Node.ln_Name = b.is_Node.ln_Name = (char *)"serverchain";
    a.is_Node.ln_Pri = 1;
    b.is_Node.ln_Pri = 0;
    a.is_Code = code;
    b.is_Code = second;
    AddIntServer(INTB_VERTB, &b);
    AddIntServer(INTB_VERTB, &a);
    Disable();
    first_runs = second_runs = 0;
    Enable();
    while (first_runs < 5)
        ;
    Disable();
    probe_s(name);
    probe_s(second_runs >= 4 ? ": the next one runs\n" : second_runs ? ": the next one runs at times\n"
                                                                    : ": the chain ends\n");
    Enable();
    RemIntServer(INTB_VERTB, &a);
    RemIntServer(INTB_VERTB, &b);
}

int main(void)
{
    test("D0 0, Z set", d0_0_z_set);
    test("D0 1, Z set", d0_1_z_set);
    test("D0 0, Z clear", d0_0_z_clear);
    test("D0 1, Z clear", d0_1_z_clear);
    return 0;
}
