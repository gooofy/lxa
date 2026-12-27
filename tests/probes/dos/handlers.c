/*
 * Probe: every volume has a handler process of its own.  The port in a lock's
 * fl_Task, in the volume's and the device's dol_Task, in fh_Type of a file and
 * the one DeviceProc() returns are the same for one volume and differ between
 * two; programs find the device of a volume by it (Directory Opus 5 took every
 * disk for the boot disk).  And what the handlers tell with ACTION_DISK_INFO,
 * ACTION_EXAMINE_OBJECT and ACTION_LOCATE_OBJECT without a lock, and Info()
 * for RAM:, which holds what is in it.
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

static struct InfoData id __attribute__((aligned(4)));
static struct FileInfoBlock fib __attribute__((aligned(4)));
static UBYTE bname[4] __attribute__((aligned(4)));
static const char *const vol[3] = { "SYS:", "RAM:", "ENV:" };
static const char *const file[3] = { "SYS:C/List", "RAM:handlers.tmp", "ENV:handlers.tmp" };

static void bstr(BPTR b)
{
    UBYTE *s = (UBYTE *)BADDR(b);
    WORD i;

    for (i = 0; s && i < s[0]; i++)
        probe_ch(s[i + 1]);
}

static void volume_name(BPTR node)
{
    if (node)
        bstr(((struct DosList *)BADDR(node))->dol_Name);
    else
        probe_s("none");
    probe_ch('\n');
}

static BOOL stricmp_bstr(BPTR b, const char *s)
{
    UBYTE *n = (UBYTE *)BADDR(b);
    WORD i;

    for (i = 0; i < n[0]; i++)
        if ((n[i + 1] ^ s[i]) & 0xdf)
            return FALSE;
    return s[i] == 0;
}

/* the device, and the volume, whose handler has this port */
static void who(struct MsgPort *port)
{
    struct DosList *dl = LockDosList(LDF_READ | LDF_DEVICES | LDF_VOLUMES);
    WORD devices = 0, volumes = 0;
    BOOL named = FALSE;

    while ((dl = NextDosEntry(dl, LDF_DEVICES | LDF_VOLUMES)))
        if (dl->dol_Task == port) {
            if (dl->dol_Type == DLT_DEVICE)
            {
                devices++;
                named = stricmp_bstr(dl->dol_Name, ((struct Node *)port->mp_SigTask)->ln_Name);
            }
            else {
                volumes++;
                probe_s("  volume ");
                bstr(dl->dol_Name);
                probe_ch('\n');
            }
        }
    UnLockDosList(LDF_READ | LDF_DEVICES | LDF_VOLUMES);
    P_LONG("  devices with it", devices);
    P_LONG("  volumes with it", volumes);
    P_BOOL("  its process has the name of the device", named);
}

/* what is below a directory: a block for each drawer, for each file one and
 * those of its contents, one at least */
static LONG tree_blocks(BPTR dir)
{
    struct FileInfoBlock *f = AllocDosObject(DOS_FIB, NULL);
    BPTR old = CurrentDir(dir), sub;
    LONG n = 0;

    if (f && Examine(dir, f))
        while (ExNext(dir, f)) {
            n++;
            if (f->fib_DirEntryType < 0)
                n += f->fib_Size > 1024 ? (f->fib_Size + 1023) / 1024 : 1;
            else if ((sub = Lock((CONST_STRPTR)f->fib_FileName, SHARED_LOCK))) {
                n += tree_blocks(sub);
                UnLock(sub);
            }
        }
    CurrentDir(old);
    FreeDosObject(DOS_FIB, f);
    return n;
}

static void ram_info(const char *when, LONG *blocks)
{
    BPTR l = Lock((CONST_STRPTR)"RAM:", SHARED_LOCK);

    probe_s(when);
    probe_ch('\n');
    if (l && Info(l, &id)) {
        P_BOOL("  as many blocks as used", id.id_NumBlocks == id.id_NumBlocksUsed);
        P_LONG("  bytes in a block", id.id_BytesPerBlock);
        P_HEX("  disk type", id.id_DiskType);
        P_LONG("  state", id.id_DiskState);
        P_LONG("  unit", id.id_UnitNumber);
        P_LONG("  blocks that the contents do not explain", id.id_NumBlocksUsed - tree_blocks(l));
        P_BOOL("  some are used", id.id_NumBlocksUsed > 0);
        if (*blocks)
            P_LONG("  blocks more than before", id.id_NumBlocksUsed - *blocks);
        *blocks = id.id_NumBlocksUsed;
    }
    UnLock(l);
}

int main(void)
{
    struct MsgPort *port[3];
    WORD i;
    BPTR fh;
    LONG blocks = 0;
    APTR mem;

    if ((fh = Open((CONST_STRPTR)file[1], MODE_NEWFILE)))
        Close(fh);
    if ((fh = Open((CONST_STRPTR)file[2], MODE_NEWFILE)))
        Close(fh);
    for (i = 0; i < 3; i++) {
        BPTR l = Lock((CONST_STRPTR)vol[i], SHARED_LOCK);
        struct FileLock *fl = (struct FileLock *)BADDR(l);
        struct DevProc *dp;

        P_SECTION(vol[i]);
        if (!l)
            continue;
        port[i] = fl->fl_Task;
        P_BOOL("fl_Task is dol_Task of fl_Volume",
               ((struct DosList *)BADDR(fl->fl_Volume))->dol_Task == port[i]);
        P_BOOL("DeviceProc() is fl_Task", DeviceProc((CONST_STRPTR)vol[i]) == port[i]);
        dp = GetDeviceProc((CONST_STRPTR)vol[i], NULL);
        P_BOOL("dvp_Port is fl_Task", dp && dp->dvp_Port == port[i]);
        FreeDeviceProc(dp);
        fh = Open((CONST_STRPTR)file[i], MODE_OLDFILE);
        P_BOOL("fh_Type is fl_Task", fh && ((struct FileHandle *)BADDR(fh))->fh_Type == port[i]);
        if (fh)
            Close(fh);
        P_LONG("type of the port's task", ((struct Node *)port[i]->mp_SigTask)->ln_Type);
        P_BOOL("the port is the process's", port[i] == &((struct Process *)port[i]->mp_SigTask)->pr_MsgPort);
        who(port[i]);

        P_LONG("ACTION_DISK_INFO", DoPkt1(port[i], ACTION_DISK_INFO, MKBADDR(&id)));
        probe_s("  volume ");
        volume_name(id.id_VolumeNode);
        P_LONG("ACTION_EXAMINE_OBJECT without a lock", DoPkt2(port[i], ACTION_EXAMINE_OBJECT, 0, MKBADDR(&fib)));
        P_STR("  name", fib.fib_FileName);
        bname[0] = 0;
        UnLock(l);
        l = DoPkt3(port[i], ACTION_LOCATE_OBJECT, 0, MKBADDR(bname), SHARED_LOCK);
        P_BOOL("ACTION_LOCATE_OBJECT of an empty name", l != 0);
        if (l) {
            probe_s("  volume ");
            volume_name(((struct FileLock *)BADDR(l))->fl_Volume);
            UnLock(l);
        }
    }
    P_SECTION("two volumes");
    P_BOOL("SYS: and RAM: have the same port", port[0] == port[1]);
    P_BOOL("RAM: and ENV: have the same port", port[1] == port[2]);

    P_SECTION("Info() of RAM:");
    ram_info("now", &blocks);
    ram_info("once more", &blocks);
    mem = AllocMem(10000, MEMF_CLEAR);
    for (i = 1; mem && i <= 4; i++) {
        static const LONG size[4] = { 1, 5000, 8192, 10000 };

        DeleteFile((CONST_STRPTR)file[1]);
        if ((fh = Open((CONST_STRPTR)file[1], MODE_NEWFILE))) {
            Write(fh, mem, size[i - 1]);
            Close(fh);
        }
        P_LONG("bytes in the file", size[i - 1]);
        ram_info("with it", &blocks);
    }
    if (mem)
        FreeMem(mem, 10000);
    DeleteFile((CONST_STRPTR)file[1]);
    DeleteFile((CONST_STRPTR)file[2]);
    ram_info("without the file", &blocks);
    return 0;
}
