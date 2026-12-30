/*
 * Probe (Task S12j): a process that a BCPL program makes with the global vector's
 * createProc() (global 33) gets no copy of its creator's local variables.
 *
 * The BCPL program is made by hand here and run with RunCommand(); its process runs
 * this program's own code, so it is removed before it begins.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static struct MsgPort *new_port = NULL;

static UWORD *put_long(UWORD *w, ULONG x)
{
    *w++ = (UWORD)(x >> 16);
    *w++ = (UWORD)x;
    return w;
}

int main(void)
{
    struct Process *me = (struct Process *)FindTask(NULL), *child;
    struct LocalVar *v;
    ULONG *seg = AllocVec(100, MEMF_PUBLIC | MEMF_CLEAR);
    UBYTE *name = AllocVec(16, MEMF_PUBLIC | MEMF_CLEAR);
    ULONG *segarray = AllocVec(40, MEMF_PUBLIC | MEMF_CLEAR);
    UWORD *w = (UWORD *)(seg + 1);
    ULONG *mine = BADDR(me->pr_SegList);

    name[0] = 4; name[1] = 'b'; name[2] = 'c'; name[3] = 'p'; name[4] = 'l';
    segarray[0] = 2; segarray[1] = mine[1]; segarray[2] = mine[2];
    SetVar("number", "42", -1, GVF_LOCAL_ONLY);

    *w++ = 0x223c; w = put_long(w, MKBADDR(segarray));  /* move.l #segarray,d1 */
    *w++ = 0x243c; w = put_long(w, 2000);               /* move.l #stack (longs),d2 */
    *w++ = 0x7600;                                      /* moveq  #0,d3 (priority) */
    *w++ = 0x283c; w = put_long(w, MKBADDR(name));      /* move.l #name,d4 */
    *w++ = 0x700c;                                      /* moveq  #12,d0 (frame) */
    *w++ = 0x286a; *w++ = 0x0084;                       /* movea.l 33*4(a2),a4 */
    *w++ = 0x4e95;                                      /* jsr    (a5) */
    *w++ = 0x23c1; w = put_long(w, (ULONG)&new_port);   /* move.l d1,new_port */
    *w++ = 0x7000;                                      /* moveq  #0,d0 */
    *w++ = 0x4e75;                                      /* rts */
    CacheClearU();
    P_LONG("rc", RunCommand(MKBADDR(seg), 8192, "\n", 1));
    P_BOOL("process", new_port != NULL);
    if (new_port)
    {
        child = (struct Process *)((UBYTE *)new_port - sizeof(struct Task));
        P_LONG("type", child->pr_Task.tc_Node.ln_Type);
        P_STR("name", child->pr_Task.tc_Node.ln_Name);
        probe_s("variables:");
        for (v = (struct LocalVar *)child->pr_LocalVars.mlh_Head; v && v->lv_Node.ln_Succ;
             v = (struct LocalVar *)v->lv_Node.ln_Succ)
        {
            probe_ch(' ');
            probe_s(v->lv_Node.ln_Name);
        }
        probe_ch('\n');
        Delay(5);
        Forbid();
        RemTask(&child->pr_Task);
        Permit();
    }
    DeleteVar("number", GVF_LOCAL_ONLY);
    FreeVec(segarray);
    FreeVec(name);
    FreeVec(seg);
    return 0;
}
