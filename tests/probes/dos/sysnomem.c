/*
 * Probe (Phase 292): System() with little memory left, again and again, waiting and
 * not.  Too little for a process: -1 and "not enough memory" (103), NP_ExitCode is
 * not called.  Enough for the process, but not for a shell in it: the same, but the
 * process has been there and ended: NP_ExitCode is called once, by it, before
 * System() returns.  The handles and the lock are the caller's then, as after every
 * -1.  (Where the limits are is a matter of the shell's size: on 3.1 about 4100 and
 * 5700 bytes, on lxa, whose shell is a file, 4600 and 70000.)
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

struct block { struct block *next; ULONG size; };

static struct block *blocks;
static struct Task *caller;
static volatile LONG calls, exit_code, exit_data, by_caller;

static LONG at_exit(register LONG code __asm("d0"), register LONG data __asm("d1"))
{
    exit_code = code;
    exit_data = data;
    by_caller = FindTask(NULL) == caller;
    calls++;
    return code;
}

/* all but `keep` bytes.  Pieces below 64 bytes stay: 3.1 hangs in System() without them */
static void take(ULONG keep)
{
    APTR room = AllocMem(keep, MEMF_ANY);
    struct block *b;
    ULONG size;

    for (size = 0x4000000; size >= 64; size >>= 1)
        while ((b = AllocMem(size, MEMF_ANY)) != NULL) {
            b->next = blocks;
            b->size = size;
            blocks = b;
        }
    FreeMem(room, keep);
}

static void give(void)
{
    struct block *b;

    while ((b = blocks) != NULL) {
        blocks = b->next;
        FreeMem(b, b->size);
    }
}

static void try(const char *what, ULONG keep, BOOL asynch, BOOL with_code)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)"T:sysnomem", MODE_NEWFILE);
    BPTR dir = Lock((STRPTR)"S:", SHARED_LOCK), copy;
    LONG rc, err, at_once, i;

    calls = exit_code = exit_data = 0;
    by_caller = FALSE;
    P_SECTION(what);
    take(keep);
    SetIoErr(0);
    rc = SystemTags((STRPTR)"Echo", SYS_Input, in, SYS_Output, out, SYS_Asynch, asynch, NP_CurrentDir, dir,
                    with_code ? NP_ExitCode : TAG_IGNORE, (ULONG)at_exit, NP_ExitData, 77, TAG_DONE);
    err = IoErr();
    at_once = calls;
    give();
    P_LONG("System()", rc);
    P_LONG(" IoErr()", err);
    for (i = 0; i < 100 && rc == 0 && !calls; i++)
        Delay(1);
    if (rc == -1)
        P_LONG(" exit code called before it returned", at_once);
    P_LONG(" called in all", calls);
    if (calls) {
        P_LONG("  code", exit_code);
        P_LONG("  data", exit_data);
        P_BOOL("  by the caller's task", by_caller);
    }
    if (rc == -1) {
        P_LONG(" the output is still ours", Write(out, "x", 1));
        copy = DupLock(dir);
        P_BOOL(" the lock, too", copy != 0);
        UnLock(copy);
    }
    if (rc == -1 || !asynch) {
        UnLock(dir);
        Close(in);
        Close(out);
    } else
        Delay(25);
}

int main(void)
{
    int i;

    caller = FindTask(NULL);
    for (i = 0; i < 2; i++) {
        try("no memory for a process", 3000, FALSE, TRUE);
        try("no memory for a process, SYS_Asynch", 3000, TRUE, TRUE);
        try("no memory for a shell", 5000, FALSE, TRUE);
        try("no memory for a shell, SYS_Asynch", 5000, TRUE, TRUE);
        try("no memory for a shell, no exit code", 5000, i, FALSE);
        try("enough", 200000, FALSE, TRUE);
        try("enough, SYS_Asynch", 200000, TRUE, TRUE);
    }
    DeleteFile((STRPTR)"T:sysnomem");
    return 0;
}
