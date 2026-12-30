/*
 * Probe (Phase 292): System() with little memory left, again and again, waiting and
 * not.  Too little for a process: -1 and "not enough memory" (103), NP_ExitCode is
 * not called, and all that the tags name is still the caller's.  Enough for the
 * process, but not for a shell in it: the same result, but the process has been there
 * and ended.  NP_ExitCode is called once, by it, before System() returns, and what is
 * the process's then is gone with it.
 *
 * What was released is asked with an exclusive lock on the drawer, or by deleting the
 * file; a lock or a handle that may be gone is not touched.
 *
 * The limits are 3900 and 5600 bytes on 3.1, 4500 and 70000 on lxa, whose shell is a
 * file.  With less than 5600 the process has no CLI on lxa: that line is only printed
 * when the shell ran (tests/exec/allmemory asks lxa with more).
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
static volatile LONG calls, exit_code, exit_data, by_caller, priority, has_cli, has_dir, has_home, has_in, has_out;

static LONG at_exit(register LONG code __asm("d0"), register LONG data __asm("d1"))
{
    struct Process *p = (struct Process *)FindTask(NULL);

    exit_code = code;
    exit_data = data;
    by_caller = FindTask(NULL) == caller;
    priority = p->pr_Task.tc_Node.ln_Pri;
    has_cli = p->pr_CLI != 0;
    has_dir = p->pr_CurrentDir != 0;
    has_home = p->pr_HomeDir != 0;
    has_in = p->pr_CIS != 0;
    has_out = p->pr_COS != 0;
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

/* a drawer that is ours again when nobody has it locked any more; else the lock is
 * still there, and it ends here */
static void asked(const char *what, const char *name, BPTR lock)
{
    BPTR all = Lock((STRPTR)name, EXCLUSIVE_LOCK);

    probe_s(what);
    probe_s(all ? "released\n" : "still ours\n");
    UnLock(all ? all : lock);
}

static void asked_file(const char *what, const char *name, BPTR fh)
{
    BOOL closed = DeleteFile((STRPTR)name) != 0;

    probe_s(what);
    probe_s(closed ? "closed\n" : "still ours\n");
    if (!closed) {
        Close(fh);
        DeleteFile((STRPTR)name);
    }
}

struct entry { BPTR next, lock; };

static void try(const char *what, ULONG keep, BOOL asynch, BOOL with_code)
{
    BPTR in, out, dir = Lock((STRPTR)"T:sysdir", SHARED_LOCK), home = Lock((STRPTR)"T:syshome", SHARED_LOCK);
    BPTR way = Lock((STRPTR)"T:syspath", SHARED_LOCK), all;
    struct entry *path = AllocVec(sizeof(*path), MEMF_PUBLIC);
    LONG rc, err, at_once, i;

    Close(Open((STRPTR)"T:sysin", MODE_NEWFILE));
    in = Open((STRPTR)"T:sysin", MODE_OLDFILE);
    out = Open((STRPTR)"T:sysout", MODE_NEWFILE);
    path->next = 0;
    path->lock = way;
    calls = exit_code = exit_data = 0;
    P_SECTION(what);
    take(keep);
    SetIoErr(0);
    rc = SystemTags((STRPTR)"Echo", SYS_Input, in, SYS_Output, out, SYS_Asynch, asynch, NP_CurrentDir, dir, NP_HomeDir, home,
                    NP_Path, MKBADDR(path), NP_Priority, 7,
                    with_code ? NP_ExitCode : TAG_IGNORE, (ULONG)at_exit, NP_ExitData, 77, TAG_DONE);
    err = IoErr();
    at_once = calls;
    give();
    P_LONG("System()", rc);
    P_LONG(" IoErr()", err);
    if (rc == 0)
        Delay(50);                      /* the process ends */
    if (rc == -1)
        P_LONG(" exit code called before it returned", at_once);
    P_LONG(" called in all", calls);
    if (calls) {
        P_LONG("  code", exit_code);
        P_LONG("  data", exit_data);
        P_BOOL("  by the caller's task", by_caller);
        P_LONG("  its priority", priority);
        if (rc == 0)
            P_BOOL("  it is a CLI", has_cli);
        P_BOOL("  it has a current directory", has_dir);
        P_BOOL("  a home directory", has_home);
        P_BOOL("  an input", has_in);
        P_BOOL("  an output", has_out);
    }
    asked(" the current directory: ", "T:sysdir", dir);
    asked(" the home directory: ", "T:syshome", home);
    all = Lock((STRPTR)"T:syspath", EXCLUSIVE_LOCK);
    probe_s(all ? " the path: released\n" : " the path: still ours\n");
    UnLock(all ? all : way);
    if (!all)
        FreeVec(path);
    asked_file(" the input: ", "T:sysin", in);
    asked_file(" the output: ", "T:sysout", out);
}

int main(void)
{
    int i;

    caller = FindTask(NULL);
    UnLock(CreateDir((STRPTR)"T:sysdir"));
    UnLock(CreateDir((STRPTR)"T:syshome"));
    UnLock(CreateDir((STRPTR)"T:syspath"));
    for (i = 0; i < 2; i++) {
        try("no memory for a process", 3000, FALSE, TRUE);
        try("no memory for a process, SYS_Asynch", 3000, TRUE, TRUE);
        try("no memory for a shell", 5000, FALSE, TRUE);
        try("no memory for a shell, SYS_Asynch", 5000, TRUE, TRUE);
        try("no memory for a shell, no exit code", 5000, FALSE, FALSE);
        try("no memory for a shell, no exit code, SYS_Asynch", 5000, TRUE, FALSE);
        try("enough", 200000, FALSE, TRUE);
        try("enough, SYS_Asynch", 200000, TRUE, TRUE);
    }
    DeleteFile((STRPTR)"T:sysdir");
    DeleteFile((STRPTR)"T:syshome");
    DeleteFile((STRPTR)"T:syspath");
    return 0;
}
