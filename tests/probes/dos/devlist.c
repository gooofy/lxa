/*
 * Probe (Phase 237b/c): the device list in DOSBase->dl_Root->rn_Info->
 * di_DevInfo, walked through dol_Next after LockDosList() (Fish ReOrg
 * walks it with NextDosEntry(), ANIMBuild raw under Forbid()).  Fred Fish
 * ANIMBuild copies every DLT_DEVICE name with a handler task into a
 * 32-byte buffer.  Only properties are printed (the
 * devices themselves differ between machines); with an argument every
 * entry is listed.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

/* the list later on: the same entries, and the date of a volume is not the
 * time of the look at it (Directory Opus 5 redraws the icon of a disk whose
 * date has changed) */
static void later(void)
{
    static struct { struct DosList *dl; struct DateStamp date; } seen[64];
    struct DosList *dl;
    int n = 0, i = 0, other = 0, dates = 0;

    dl = LockDosList(LDF_READ | LDF_ALL);
    while (n < 64 && (dl = NextDosEntry(dl, LDF_ALL))) {
        seen[n].dl = dl;
        if (dl->dol_Type == DLT_VOLUME)
            seen[n].date = dl->dol_misc.dol_volume.dol_VolumeDate;
        n++;
    }
    UnLockDosList(LDF_READ | LDF_ALL);
    Delay(5);
    dl = LockDosList(LDF_READ | LDF_ALL);
    while (i < 64 && (dl = NextDosEntry(dl, LDF_ALL))) {
        if (i >= n || seen[i].dl != dl)
            other++;
        else if (dl->dol_Type == DLT_VOLUME &&
                 CompareDates(&seen[i].date, &dl->dol_misc.dol_volume.dol_VolumeDate))
            dates++;
        i++;
    }
    UnLockDosList(LDF_READ | LDF_ALL);
    P_BOOL("later on: as many entries", i == n);
    P_LONG("later on: entries that are others", other);
    P_LONG("later on: volumes with another date", dates);
}

/* the volume mounted last comes first: RAM: before the boot disk */
static void order(void)
{
    BPTR sys = Lock((CONST_STRPTR)"SYS:", SHARED_LOCK), ram = Lock((CONST_STRPTR)"RAM:", SHARED_LOCK);
    struct DosList *dl;
    int n = 0, at_sys = -1, at_ram = -1;

    dl = LockDosList(LDF_READ | LDF_VOLUMES);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES))) {
        if (dl == (struct DosList *)BADDR(((struct FileLock *)BADDR(sys))->fl_Volume))
            at_sys = n;
        if (dl == (struct DosList *)BADDR(((struct FileLock *)BADDR(ram))->fl_Volume))
            at_ram = n;
        n++;
    }
    UnLockDosList(LDF_READ | LDF_VOLUMES);
    UnLock(sys);
    UnLock(ram);
    P_LONG("place of RAM:'s volume", at_ram);
    P_BOOL("the boot volume is the last one", at_sys == n - 1);
}

int main(int argc, char **argv)
{
    struct RootNode *root = DOSBase->dl_Root;
    struct DosInfo *info = (struct DosInfo *)BADDR(root->rn_Info);
    struct DosList *dl;
    int devices = 0, with_task = 0, longest = 0, volumes = 0, assigns = 0, bad = 0;

    LockDosList(LDF_READ | LDF_ALL);
    for (dl = (struct DosList *)BADDR(info->di_DevInfo); dl; dl = (struct DosList *)BADDR(dl->dol_Next)) {
        UBYTE *name = (UBYTE *)BADDR(dl->dol_Name);
        int len = name ? name[0] : -1;
        if (argc > 1) {
            probe_s("type ");
            probe_dec(dl->dol_Type);
            probe_s(" task ");
            probe_s(dl->dol_Task ? "set" : "NULL");
            probe_s(" name ");
            if (name) {
                int i;
                for (i = 1; i <= len; i++)
                    probe_ch(name[i]);
            } else
                probe_s("(NULL)");
            probe_ch('\n');
        }
        if (!name || len == 0)
            bad++;
        if (dl->dol_Type == DLT_DEVICE) {
            devices++;
            if (dl->dol_Task) {
                with_task++;
                if (len > longest)
                    longest = len;
            }
        } else if (dl->dol_Type == DLT_VOLUME)
            volumes++;
        else
            assigns++;
    }
    UnLockDosList(LDF_READ | LDF_ALL);
    P_BOOL("has devices", devices > 0);
    P_BOOL("has a device with a handler task", with_task > 0);
    P_BOOL("has volumes", volumes > 0);
    P_BOOL("names of devices with a task fit 30 characters", longest <= 30);
    P_BOOL("every entry has a name", bad == 0);
    later();
    order();
    return 0;
}
