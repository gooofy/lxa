/*
 * Probe (Phase 237): SuperState()/UserState().  SuperState() enters
 * supervisor mode on the caller's stack and returns the old system stack,
 * UserState() goes back.  Fish ILBM_Killer reads the VBR in between;
 * where it points is printed as a class.  SuperState() in supervisor mode
 * (Task S12j) changes nothing and returns NULL.  UserState(NULL) is left out:
 * it hangs the reference.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static UWORD read_sr(void)
{
    UWORD sr;
    __asm__ __volatile__ ("move.w sr,%0" : "=d" (sr));   /* privileged on 68010+ */
    return sr;
}

static ULONG read_vbr(void)
{
    register ULONG v __asm("d0");
    __asm__ __volatile__ (".short 0x4e7a,0x0801" : "=r" (v));   /* movec vbr,d0 */
    return v;
}

/* written by twice() */
ULONG g_second = 1, g_moved = 1, g_a5 = 0, g_d2 = 0, g_reached = 0;

extern void twice(void);
__asm__(
"       .text                                                                   \n"
"       .even                                                                   \n"
"       .globl  _twice                                                          \n"
"_twice:                                                                        \n"
"       movem.l d2-d7/a2-a6,-(sp)                                               \n"
"       move.l  4.w,a6                                                          \n"
"       jsr     -150(a6)                        | SuperState()                  \n"
"       move.l  d0,d7                                                           \n"
"       move.l  #0x12345678,d2                                                  \n"
"       move.l  #0x4321,a5                                                      \n"
"       move.l  sp,a3                                                           \n"
"       jsr     -150(a6)                                                        \n"
"       move.l  d0,_g_second                                                    \n"
"       move.l  a3,d1                                                           \n"
"       sub.l   sp,d1                                                           \n"
"       move.l  d1,_g_moved                                                     \n"
"       move.l  a3,sp                                                           \n"
"       move.l  a5,_g_a5                                                        \n"
"       move.l  d2,_g_d2                                                        \n"
"       addq.l  #1,_g_reached                                                   \n"
"       move.l  d7,d0                                                           \n"
"       jsr     -156(a6)                                                        \n"
"       movem.l (sp)+,d2-d7/a2-a6                                               \n"
"       rts                                                                     \n"
);

int main(void)
{
    APTR ssp;
    UWORD sr;
    ULONG vbr;

    P_SECTION("SuperState/UserState");
    ssp = SuperState();
    sr = read_sr();
    vbr = read_vbr();
    UserState(ssp);
    P_NULL("SuperState() result", ssp);
    P_BOOL("supervisor bit set after SuperState", sr & 0x2000);
    P_BOOL("continued after UserState", TRUE);
    /* Phase 237b: where the exception vectors live - programs write through
     * NULL pointers into low memory (Fish 60or80 sets a window title at
     * NULL+32, i.e. the privilege violation vector at VBR 0) */
    probe_s("VBR ");
    probe_s(vbr == 0 ? "0" : (vbr < 0x00200000 ? "chip RAM" : (vbr >= 0x00f80000 && vbr < 0x01000000 ? "ROM" : "fast RAM")));
    probe_ch('\n');
    P_SECTION("SuperState() in supervisor mode");
    probe_flush();
    twice();
    P_LONG("second result", (LONG)g_second);
    P_LONG("stack pointer moved", (LONG)g_moved);
    P_HEX("a5", g_a5);
    P_HEX("d2", g_d2);
    P_LONG("reached", (LONG)g_reached);
    return 0;
}
