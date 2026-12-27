/*
 * Probe: what GetDeviceProc() and DeviceProc() say about a device, a volume,
 * an assign, an assign with two drawers and names without a colon, and that
 * neither uses up anything: hundreds of calls, then a lock is still to be had.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static void whose(const char *label, BPTR lock)
{
    char name[64];

    if (!lock)
        P_STR(label, "none");
    else if (NameFromLock(lock, (STRPTR)name, sizeof(name)))
        P_STR(label, name);
    else
        P_STR(label, "?");
}

static void one(const char *name)
{
    struct DevProc *dp = NULL;
    struct FileLock *cd = (struct FileLock *)BADDR(((struct Process *)FindTask(NULL))->pr_CurrentDir);
    struct MsgPort *port;
    LONG err, n;

    P_SECTION(name);
    for (n = 0; n < 4; n++) {
        SetIoErr(4711);
        dp = GetDeviceProc((CONST_STRPTR)name, dp);
        err = IoErr();
        if (!dp) {
            P_LONG("no more, error", err);
            break;
        }
        P_LONG("error", err);
        P_BOOL("  port", dp->dvp_Port != NULL);
        whose("  lock", dp->dvp_Lock);
        P_BOOL("  lock is the current directory", dp->dvp_Lock && (struct FileLock *)BADDR(dp->dvp_Lock) == cd);
        P_HEX("  flags", dp->dvp_Flags);
        if (dp->dvp_DevNode)
            P_LONG("  node's type", dp->dvp_DevNode->dol_Type);
        else
            P_STR("  node", "none");
    }
    if (dp)
        FreeDeviceProc(dp);
    SetIoErr(4711);
    port = DeviceProc((CONST_STRPTR)name);
    err = IoErr();
    P_BOOL("DeviceProc", port != NULL);
    if (port && err > 1000)
        whose("  result 2", (BPTR)err);
    else
        P_LONG("  result 2", err);
}

static void many(const char *name)
{
    struct DevProc *dp;
    LONG i, got = 0, ports = 0;
    BPTR l;

    P_SECTION(name);
    for (i = 0; i < 600; i++)
        if ((dp = GetDeviceProc((CONST_STRPTR)name, NULL))) {
            got++;
            FreeDeviceProc(dp);
        }
    for (i = 0; i < 600; i++)
        if (DeviceProc((CONST_STRPTR)name))
            ports++;
    P_LONG("GetDeviceProc", got);
    P_LONG("DeviceProc", ports);
    l = Lock((CONST_STRPTR)name, SHARED_LOCK);
    P_BOOL("a lock after them", l != 0);
    if (l)
        UnLock(l);
}

/* type of an assign in the list */
static void type(const char *name)
{
    struct DosList *dl = LockDosList(LDF_READ | LDF_ASSIGNS);

    dl = FindDosEntry(dl, (CONST_STRPTR)name, LDF_ASSIGNS);
    P_LONG(name, dl ? dl->dol_Type : -99);
    if (dl && dl->dol_Type != DLT_DIRECTORY)
        P_STR("  name", (char *)dl->dol_misc.dol_assign.dol_AssignName);
    if (dl && dl->dol_Type == DLT_DIRECTORY)
        P_BOOL("  more drawers", dl->dol_misc.dol_assign.dol_List != NULL);
    UnLockDosList(LDF_READ | LDF_ASSIGNS);
}

/* the last call returns NULL: is the structure gone with it? */
static void last_call(void)
{
    struct DevProc *dp;
    LONG i, before = 0, lost;

    P_SECTION("no more entries");
    for (i = 0; i < 101; i++) {
        if (i == 1)
            before = AvailMem(MEMF_ANY);
        dp = GetDeviceProc((CONST_STRPTR)"RAM:", NULL);
        if (dp)
            GetDeviceProc((CONST_STRPTR)"RAM:", dp);
    }
    lost = before - (LONG)AvailMem(MEMF_ANY);
    P_BOOL("structures lost", lost >= 100 * (LONG)sizeof(struct DevProc));
}

/* a program may keep what it got while others change the list */
static void kept(void)
{
    struct DevProc *dp = GetDeviceProc((CONST_STRPTR)"ONEDIR:", NULL);

    P_SECTION("kept over a change of the list");
    AssignPath((CONST_STRPTR)"THIRD", (CONST_STRPTR)"RAM:DevProcB");
    type("THIRD");
    whose("lock", dp->dvp_Lock);
    P_LONG("node's type", dp->dvp_DevNode->dol_Type);
    FreeDeviceProc(dp);
    AssignLock((CONST_STRPTR)"THIRD", 0);
}

int main(void)
{
    BPTR old = CurrentDir(Lock((CONST_STRPTR)"SYS:C", SHARED_LOCK));

    UnLock(CreateDir((CONST_STRPTR)"RAM:DevProcA"));
    UnLock(CreateDir((CONST_STRPTR)"RAM:DevProcB"));
    AssignLock((CONST_STRPTR)"ONEDIR", Lock((CONST_STRPTR)"RAM:DevProcA", SHARED_LOCK));
    AssignLock((CONST_STRPTR)"TWODIRS", Lock((CONST_STRPTR)"RAM:DevProcA", SHARED_LOCK));
    AssignAdd((CONST_STRPTR)"TWODIRS", Lock((CONST_STRPTR)"RAM:DevProcB", SHARED_LOCK));

    one("RAM:");
    one("RAM:T/x");
    one("Ram Disk:");
    one("ONEDIR:");
    one("ONEDIR:deep/file");
    one("TWODIRS:");
    one("C/List");
    one("");
    one(":T");
    one("PROGDIR:x");
    one("NIL:");

    P_SECTION("late and path");
    AssignLate((CONST_STRPTR)"LATER", (CONST_STRPTR)"RAM:DevProcA");
    AssignPath((CONST_STRPTR)"PATHA", (CONST_STRPTR)"RAM:DevProcA");
    type("ONEDIR");
    type("TWODIRS");
    type("LATER");
    type("PATHA");
    one("LATER:");
    one("PATHA:");
    type("LATER");
    type("PATHA");
    last_call();
    kept();

    many("RAM:");
    many("Ram Disk:");
    many("SYS:");
    many("TWODIRS:");
    many("List");
    many("PATHA:");

    AssignLock((CONST_STRPTR)"ONEDIR", 0);
    AssignLock((CONST_STRPTR)"TWODIRS", 0);
    AssignLock((CONST_STRPTR)"LATER", 0);
    AssignLock((CONST_STRPTR)"PATHA", 0);
    UnLock(CurrentDir(old));
    DeleteFile((CONST_STRPTR)"RAM:DevProcA");
    DeleteFile((CONST_STRPTR)"RAM:DevProcB");
    return 0;
}
