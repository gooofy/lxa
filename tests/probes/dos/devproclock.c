/*
 * Probe: GetDeviceProc() on a late assign by a program that has the DosList
 * locked for reading.  Another process does it, for it may have to wait.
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

static volatile BOOL g_done;
static BOOL g_got, g_port, g_lock, g_open;
static LONG g_flags, g_type;

static void worker(void)
{
    struct DevProc *dp;
    BPTR l;

    LockDosList(LDF_READ | LDF_ALL);
    dp = GetDeviceProc((CONST_STRPTR)"LATELOCK:", NULL);
    if (dp) {
        g_got = TRUE;
        g_port = dp->dvp_Port != NULL;
        g_lock = dp->dvp_Lock != 0;
        g_flags = dp->dvp_Flags;
        g_type = dp->dvp_DevNode ? dp->dvp_DevNode->dol_Type : -1;
        if (g_lock) {
            l = DupLock(dp->dvp_Lock);
            g_open = l != 0;
            UnLock(l);
        }
        FreeDeviceProc(dp);
    }
    UnLockDosList(LDF_READ | LDF_ALL);
    g_done = TRUE;
}

int main(void)
{
    struct DosList *dl;
    int i;

    AssignLate((CONST_STRPTR)"LATELOCK", (CONST_STRPTR)"RAM:");
    CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 8192, TAG_END);
    for (i = 0; i < 100 && !g_done; i++)
        Delay(1);
    P_BOOL("it returns", g_done);
    if (!g_done)
        return 0;
    P_BOOL("found", g_got);
    P_BOOL("port", g_port);
    P_BOOL("lock", g_lock);
    P_BOOL("the lock is good", g_open);
    P_HEX("flags", g_flags);
    P_LONG("node's type", g_type);
    dl = FindDosEntry(LockDosList(LDF_READ | LDF_ALL), (CONST_STRPTR)"LATELOCK", LDF_ASSIGNS);
    P_LONG("type afterwards", dl ? dl->dol_Type : -1);
    UnLockDosList(LDF_READ | LDF_ALL);
    AssignLock((CONST_STRPTR)"LATELOCK", 0);
    return 0;
}
