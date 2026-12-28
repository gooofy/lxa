/*
 * Probe (Task S12b): what ErrorReport() asks about volumes and devices with names
 * as long as they may be, and about a lock whose path is long.  A replacement of EasyRequestArgs()
 * prints the texts, so no requester is shown.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase;

static void putch(register char c __asm("d0"), register char **p __asm("a3"))
{
    *(*p)++ = c;
}

static LONG ask(register struct Window *w __asm("a0"), register struct EasyStruct *es __asm("a1"),
                register ULONG *idcmp __asm("a2"), register APTR args __asm("a3"))
{
    static char text[1024];
    char *p = text;

    RawDoFmt((STRPTR)es->es_TextFormat, args, (VOID (*)())putch, &p);
    probe_s("  \"");
    for (p = text; *p; p++)
        if (*p == '\n')
            probe_s("\\n");
        else
            probe_ch(*p);
    probe_s("\"\n");
    return 0;
}

static void name(char *buf, WORD len)
{
    WORD i;

    for (i = 0; i < len; i++)
        buf[i] = i % 10 ? 'a' + i % 10 : '0' + i / 10 % 10;
    buf[len] = 0;
}

/* a volume and a device of that name, both with the same port */
static void entries(WORD len)
{
    static char n[256];
    struct MsgPort *port = CreateMsgPort();
    struct DosList *vol, *dev;

    name(n, len);
    probe_s("## names of ");
    probe_dec(len);
    probe_ch('\n');
    vol = MakeDosEntry((STRPTR)n, DLT_VOLUME);
    n[0] = 'D';
    dev = MakeDosEntry((STRPTR)n, DLT_DEVICE);
    if (!port || !vol || !dev)
        return;
    vol->dol_Task = dev->dol_Task = port;
    AddDosEntry(vol);
    AddDosEntry(dev);
    ErrorReport(ERROR_DISK_FULL, REPORT_VOLUME, (ULONG)MKBADDR(vol), NULL);
    ErrorReport(ERROR_NOT_A_DOS_DISK, REPORT_VOLUME, (ULONG)MKBADDR(vol), NULL);
    ErrorReport(ABORT_BUSY, REPORT_VOLUME, (ULONG)MKBADDR(vol), NULL);
    LockDosList(LDF_VOLUMES | LDF_DEVICES | LDF_WRITE);
    RemDosEntry(vol);
    RemDosEntry(dev);
    UnLockDosList(LDF_VOLUMES | LDF_DEVICES | LDF_WRITE);
    FreeDosEntry(vol);
    FreeDosEntry(dev);
    DeleteMsgPort(port);
}

/* a file whose path has more than 255 characters when it begins with the volume's name */
static void deep(void)
{
    static char path[300];
    BPTR lock, fh;
    WORD i;

    P_SECTION("a long path");
    strcpy(path, "RAM:");
    for (i = 0; i < 8; i++)
    {
        name(path + strlen(path), 29);
        lock = CreateDir((STRPTR)path);
        if (lock)
            UnLock(lock);
        strcat(path, "/");
    }
    strcat(path, "long.file");
    P_LONG("length", strlen(path));
    fh = Open((STRPTR)path, MODE_NEWFILE);
    probe_s(fh ? "open\n" : "not open\n");
    ErrorReport(ERROR_DISK_FULL, REPORT_STREAM, fh, NULL);
    if (fh)
        Close(fh);
    lock = Lock((STRPTR)path, ACCESS_READ);
    probe_s(lock ? "locked\n" : "not locked\n");
    ErrorReport(ERROR_DISK_FULL, REPORT_LOCK, lock, NULL);
    UnLock(lock);
    for (i = 0; i < 9; i++)
    {
        DeleteFile((STRPTR)path);
        *PathPart((STRPTR)path) = 0;
    }
}

int main(void)
{
    APTR old;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = NULL;
    old = SetFunction((struct Library *)IntuitionBase, -588, (ULONG (*)())ask);
    entries(8);
    entries(16);        /* 3.1's own buffer for the last line has room for 18 */
    deep();
    SetFunction((struct Library *)IntuitionBase, -588, (ULONG (*)())old);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
