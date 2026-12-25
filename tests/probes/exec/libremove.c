/*
 * Probe (Phase 281): a process that opens a disk library is removed.
 * - While the library is loaded: it stays and can be opened;
 * - while it waits for its turn: the next one opens.
 */
#include "liblife/openers.h"

/* remove a process that waits; its memory stays allocated, so that whoever
 * still touches it does no harm */
static void remove(struct Process *p)
{
    struct List *l = &p->pr_Task.tc_MemEntry;

    Forbid();
    l->lh_Head = (struct Node *)&l->lh_Tail;
    l->lh_Tail = NULL;
    l->lh_TailPred = (struct Node *)&l->lh_Head;
    RemTask(&p->pr_Task);
    Permit();
}

int main(void)
{
    struct Process *p;

    if (!setup())
        return 20;

    begin("the opener is removed during Init", INIT_DELAYS);
    p = start("opener", opener0, 0);
    P_BOOL("Init runs", reached(&g_inits));
    remove(p);
    start("opener", opener1, 0);
    P_BOOL("another opener is back", reached(&g_done[1]));
    P_NULL("OpenLibrary", g_lib[1]);
    P_BOOL("Init has ended", reached(&g_ended));
    start("opener", opener0, 0);
    P_BOOL("a new opener is back", reached(&g_done[0]));
    P_NULL("OpenLibrary", g_lib[0]);
    P_LONG("Init calls", g_inits);

    begin("an opener is removed while it waits", INIT_DELAYS);
    start("opener", opener0, 0);
    P_BOOL("Init runs", reached(&g_inits));
    p = start("opener", opener1, 0);
    start("opener", opener2, 0);
    Delay(5);
    P_BOOL("the second is back", g_done[1]);
    if (!g_done[1])
        remove(p);
    P_BOOL("the third is back", reached(&g_done[2]));
    P_NULL("OpenLibrary", g_lib[2]);
    P_BOOL("the first is back", reached(&g_done[0]));
    P_NULL("OpenLibrary", g_lib[0]);
    start("opener", opener1, 0);
    P_BOOL("the second library again: back", reached(&g_done[1]));
    P_NULL("OpenLibrary", g_lib[1]);

    cleanup();
    return 0;
}
