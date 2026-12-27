/*
 * Probe (Phase 258): no interrupt server runs between Disable() and
 * Enable(), however soon Disable() follows the Enable() that lets a waiting
 * vertical blank in, and none is lost.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

/* the server counts in assembler: D0 = 0 lets the others run */
volatile ULONG disabled, calls, wrong;
extern void server(void);
__asm__(
    "    .text\n"
    "_server:\n"
    "    addq.l #1,_calls\n"
    "    tst.l _disabled\n"
    "    beq 1f\n"
    "    addq.l #1,_wrong\n"
    "1:  moveq #0,d0\n"
    "    rts\n");

int main(void)
{
    static struct Interrupt is;
    struct ExecBase *sb = SysBase;
    ULONG n, spins = 0;
    volatile ULONG i;

    is.is_Node.ln_Type = NT_INTERRUPT;
    is.is_Node.ln_Name = "disabled";
    is.is_Code = (void (*)())server;
    AddIntServer(INTB_VERTB, &is);
    /* 100 vertical blanks, most of them while interrupts are off */
    for (n = 0; calls < 100 && n < 2000000; n++) {
        Disable();
        disabled = 1;
        for (i = 0; i < 20; i++)
            spins++;
        disabled = 0;
        Enable();
    }
    RemIntServer(INTB_VERTB, &is);
    P_BOOL("100 vertical blanks came", calls >= 100);
    P_LONG("in Disable()", wrong);
    P_BOOL("interrupts are on", sb->IDNestCnt < 0);
    return spins == 0;
}
