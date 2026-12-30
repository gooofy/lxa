/*
 * Probe (Task S12j): Supervisor() called in supervisor mode.  The function ends
 * with RTE as always, so it needs a whole exception frame, on a 68010 and later
 * with a format word.  Asm-Pro's debugger calls it so, and in the end it puts a
 * status register and a program counter on that frame and leaves with RTE: the
 * processor then takes the frame's status register for a format word.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

/* written by the functions */
UWORD g_user_frame[4] = {0}, g_super_frame[4] = {0};
ULONG g_before = 0, g_after = 0, g_result = 0, g_kept = 0, g_reached = 0, g_ssp = 0;

extern void nested(void);
extern void leaves(void);

__asm__(
"       .text                                                                   \n"
"       .even                                                                   \n"
"       .globl  _nested                                                         \n"
"_nested:                                                                       \n"
"       movem.l d2-d7/a2-a6,-(sp)                                               \n"
"       move.l  4.w,a6                                                          \n"
"       lea     1f,a5                                                           \n"
"       jsr     -30(a6)                                                         \n"
"       movem.l (sp)+,d2-d7/a2-a6                                               \n"
"       rts                                                                     \n"
"1:     movem.l (sp),d0-d1                      | the frame from user mode      \n"
"       movem.l d0-d1,_g_user_frame                                             \n"
"       move.l  #0x12345678,d2                                                  \n"
"       move.l  sp,_g_before                                                    \n"
"       lea     2f,a5                                                           \n"
"       jsr     -30(a6)                                                         \n"
"       move.l  sp,_g_after                                                     \n"
"       move.l  d0,_g_result                                                    \n"
"       move.l  d2,_g_kept                                                      \n"
"       rte                                                                     \n"
"2:     movem.l (sp),d0-d1                                                      \n"
"       movem.l d0-d1,_g_super_frame                                            \n"
"       moveq   #42,d0                                                          \n"
"       rte                                                                     \n"
"                                                                               \n"
"       .globl  _leaves                                                         \n"
"_leaves:                                                                       \n"
"       movem.l d2-d7/a2-a6,-(sp)                                               \n"
"       move.l  4.w,a6                                                          \n"
"       lea     1f,a5                                                           \n"
"       jsr     -30(a6)                                                         \n"
"       movem.l (sp)+,d2-d7/a2-a6                                               \n"
"       rts                                                                     \n"
"1:     move.l  sp,_g_ssp                                                       \n"
"       lea     2f,a5                                                           \n"
"       jsr     -30(a6)                                                         \n"
"2:     move.l  #3f,-(sp)                                                       \n"
"       move.w  #0,-(sp)                                                        \n"
"       rte                                                                     \n"
"3:     addq.l  #1,_g_reached                   | in user mode                  \n"
"       lea     4f,a5                                                           \n"
"       jmp     -30(a6)                                                         \n"
"4:     move.l  _g_ssp,sp                       | back in the first function    \n"
"       rte                                                                     \n"
);

int main(void)
{
    P_SECTION("Supervisor() in supervisor mode");
    nested();
    P_HEX("status register from user mode, S and I", g_user_frame[0] & 0x2700);
    P_LONG("format from user mode", g_user_frame[3] >> 12);
    P_HEX("status register from supervisor mode, S and I", g_super_frame[0] & 0x2700);
    P_HEX("format word from supervisor mode", g_super_frame[3]);
    P_LONG("stack pointer afterwards", (LONG)(g_after - g_before));
    P_LONG("the result", (LONG)g_result);
    P_HEX("d2", g_kept);
    P_SECTION("left with a frame on that frame");
    leaves();
    P_LONG("reached", (LONG)g_reached);
    return 0;
}
