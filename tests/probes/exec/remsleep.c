/*
 * Probe (Phase 281): a process that is removed while it waits for a file
 * operation is not touched when that operation ends: nothing takes it
 * from a list or makes it ready.  The probe keeps the memory of the
 * removed process, links its node to two nodes of its own and looks
 * whether they change.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/lists.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static volatile LONG g_reads;

static void reader(void)
{
    static UBYTE buf[16];
    BPTR fh = Open((STRPTR)"LIBS:asl.library", MODE_OLDFILE);

    for (;;) {
        Seek(fh, 0, OFFSET_BEGINNING);
        Read(fh, buf, 16);
        g_reads++;
    }
}

int main(void)
{
    static struct Node before, after;
    struct Process *p;
    struct List *l;
    LONG reads;
    int i;

    p = CreateNewProcTags(NP_Entry, (ULONG)reader, NP_Priority, 0, NP_Name, (ULONG)"reader", TAG_DONE);
    if (!p)
        return 20;
    for (i = 0; i < 100 && g_reads < 3; i++)
        Delay(1);
    P_BOOL("it reads", g_reads >= 3);
    /* 3.1's handlers may be too fast to be seen: then it is just ready */
    for (i = 0; ; i++) {
        Forbid();
        if (p->pr_Task.tc_State == TS_WAIT || i >= 50)
            break;
        Permit();
        Delay(1);
    }
    /* RemTask() must not free the memory */
    l = &p->pr_Task.tc_MemEntry;
    l->lh_Head = (struct Node *)&l->lh_Tail;
    l->lh_Tail = NULL;
    l->lh_TailPred = (struct Node *)&l->lh_Head;
    RemTask(&p->pr_Task);
    reads = g_reads;
    before.ln_Succ = after.ln_Pred = (struct Node *)p;
    p->pr_Task.tc_Node.ln_Pred = &before;
    p->pr_Task.tc_Node.ln_Succ = &after;
    p->pr_Task.tc_State = TS_WAIT;
    p->pr_Task.tc_SigWait = 0;
    Permit();

    Delay(25);
    P_BOOL("the nodes around it are unchanged",
           before.ln_Succ == (struct Node *)p && after.ln_Pred == (struct Node *)p);
    P_LONG("tc_State", p->pr_Task.tc_State);
    P_LONG("reads since", g_reads - reads);
    return 0;
}
