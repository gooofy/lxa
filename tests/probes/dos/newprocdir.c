/*
 * Probe (Phase 276): the current and the home directory of a process when
 * its creator names none, and with a current directory that is locked
 * exclusively.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static struct Task *parent;
static BPTR parent_dir, parent_home;
static BOOL has_dir, own_dir, same_dir, has_home, own_home;

static void child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);

    has_dir = me->pr_CurrentDir != 0;
    own_dir = me->pr_CurrentDir != parent_dir;
    same_dir = has_dir && SameLock(me->pr_CurrentDir, parent_dir) == LOCK_SAME;
    has_home = me->pr_HomeDir != 0;
    own_home = me->pr_HomeDir != parent_home;
    Forbid();
    Signal(parent, SIGBREAKF_CTRL_F);
}

static void start(const char *what, ULONG tag)
{
    struct TagItem tags[] = {{NP_Entry, (ULONG)child}, {tag, 0}, {TAG_DONE, 0}};

    probe_s(what);
    probe_ch('\n');
    if (!CreateNewProc(tags))
        return;
    Wait(SIGBREAKF_CTRL_F);
    P_LONG("  current directory", has_dir);
    P_LONG("  the parent's", same_dir);
    P_LONG("  a lock of its own", own_dir);
    P_LONG("  home directory", has_home);
    P_LONG("  a lock of its own", own_home);
}

int main(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BPTR dir = CreateDir((STRPTR)"RAM:newprocdir"), old, l;
    int i;

    if (!dir)
        return 20;
    UnLock(dir);
    dir = Lock((STRPTR)"RAM:newprocdir", SHARED_LOCK);
    old = CurrentDir(dir);
    parent = &me->pr_Task;
    parent_dir = dir;
    parent_home = me->pr_HomeDir;
    start("no tag", TAG_IGNORE);
    start("NP_CurrentDir 0", NP_CurrentDir);
    start("NP_HomeDir 0", NP_HomeDir);
    P_LONG("System(\"CD\")", SystemTagList((STRPTR)"CD", NULL));

    /* the child's lock goes with the child */
    CurrentDir(old);
    UnLock(dir);
    for (i = 0; i < 20 && !(l = Lock((STRPTR)"RAM:newprocdir", EXCLUSIVE_LOCK)); i++)
        Delay(5);
    P_LONG("exclusive lock afterwards", l != 0);
    if (l)
    {
        old = CurrentDir(l);
        P_LONG("exclusive: System(\"CD\")", SystemTagList((STRPTR)"CD", NULL));
        CurrentDir(old);
        UnLock(l);
    }
    P_LONG("deleted", DeleteFile((STRPTR)"RAM:newprocdir") != 0);
    return 0;
}
