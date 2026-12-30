/*
 * Probe (Phase 292): Delay() of a program that has no signal bit left waits all the
 * same, and a SIGF_SINGLE that was pending before is pending afterwards; with bits
 * left, too.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static LONG ticks(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return ds.ds_Minute * 3000 + ds.ds_Tick;
}

static void try(const char *what, ULONG pending)
{
    LONG before, waited;
    ULONG after;

    SetSignal(pending, SIGF_SINGLE);
    before = ticks();
    Delay(20);
    waited = ticks() - before;
    after = SetSignal(0, SIGF_SINGLE) & SIGF_SINGLE;
    P_SECTION(what);
    P_BOOL("it waited", waited >= 20 && waited < 30);
    P_HEX("SIGF_SINGLE afterwards", after);
}

int main(void)
{
    BYTE taken[32];
    int n = 0;

    try("not pending", 0);
    try("pending", SIGF_SINGLE);
    while (n < 32 && (taken[n] = AllocSignal(-1)) >= 0)
        n++;
    try("no bit left, not pending", 0);
    try("no bit left, pending", SIGF_SINGLE);
    while (n)
        FreeSignal(taken[--n]);
    return 0;
}
