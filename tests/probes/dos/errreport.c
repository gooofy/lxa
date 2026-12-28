/*
 * Probe (Task S12b): what ErrorReport() asks, for every error and every kind
 * of object.  A replacement of EasyRequestArgs() prints the requester and
 * answers it, so none is shown.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase;

static volatile LONG g_answer, g_asked;

static void put_line(const char *s)
{
    for (; *s; s++)
        if (*s == '\n')
            probe_s("\\n");
        else
            probe_ch(*s);
}

static void putch(register char c __asm("d0"), register char **p __asm("a3"))
{
    *(*p)++ = c;
}

static LONG ask(register struct Window *w __asm("a0"), register struct EasyStruct *es __asm("a1"),
                register ULONG *idcmp __asm("a2"), register APTR args __asm("a3"))
{
    static char text[512];
    char *p = text;

    g_asked++;
    RawDoFmt((STRPTR)es->es_TextFormat, args, (VOID (*)())putch, &p);
    probe_s("  \""); put_line(text); probe_s("\" ");
    put_line(es->es_Title ? (const char *)es->es_Title : "(no title)");
    probe_s(" ["); put_line((const char *)es->es_GadgetFormat); probe_s("]");
    if (idcmp)
    {
        probe_s(" idcmp "); probe_hex(*idcmp, 8);
    }
    probe_ch('\n');
    return g_answer;
}

static void one(const char *name, LONG code, LONG type, ULONG arg, struct MsgPort *port)
{
    LONG r;

    g_asked = 0;
    probe_s(name); probe_ch('\n');
    SetIoErr(code == ERROR_OBJECT_NOT_FOUND ? 7 : 0);   /* 3.1 shows it as the unit of a handler that knows none */
    r = ErrorReport(code, type, arg, port);
    probe_s("  -> "); probe_dec(r); probe_s(" IoErr "); probe_dec(IoErr());
    if (!g_asked)
        probe_s(" not asked");
    probe_ch('\n');
}

int main(void)
{
    static const struct { const char *name; LONG code; } codes[] = {
        { "ERROR_DISK_NOT_VALIDATED", ERROR_DISK_NOT_VALIDATED },
        { "ERROR_DISK_WRITE_PROTECTED", ERROR_DISK_WRITE_PROTECTED },
        { "ERROR_DEVICE_NOT_MOUNTED", ERROR_DEVICE_NOT_MOUNTED },
        { "ERROR_DISK_FULL", ERROR_DISK_FULL },
        { "ERROR_NOT_A_DOS_DISK", ERROR_NOT_A_DOS_DISK },
        { "ERROR_NO_DISK", ERROR_NO_DISK },
        { "ABORT_BUSY", ABORT_BUSY },
        { "ABORT_DISK_ERROR", ABORT_DISK_ERROR },
    };
    struct DosList *dl;
    struct DeviceList *vol;
    struct MsgPort *ram;
    BPTR lock, fh;
    APTR old;
    int i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = NULL;
    lock = Lock((STRPTR)"RAM:", ACCESS_READ);
    fh = Open((STRPTR)"RAM:errreport.tmp", MODE_NEWFILE);
    ram = DeviceProc((STRPTR)"RAM:");
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    vol = (struct DeviceList *)FindDosEntry(dl, (STRPTR)"Ram Disk", LDF_VOLUMES);
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    if (!lock || !fh || !vol || !ram)
        return 20;

    old = SetFunction((struct Library *)IntuitionBase, -588, (ULONG (*)())ask);
    for (i = 0; i < 8; i++)
    {
        probe_s("-- "); probe_s(codes[i].name); probe_ch('\n');
        one("volume", codes[i].code, REPORT_VOLUME, (ULONG)MKBADDR(vol), NULL);
        one("lock", codes[i].code, REPORT_LOCK, (ULONG)lock, NULL);
        one("stream", codes[i].code, REPORT_STREAM, (ULONG)fh, NULL);
        one("task", codes[i].code, REPORT_TASK, 0, ram);
        one("insert", codes[i].code, REPORT_INSERT, (ULONG)"S12b:dir/file", NULL);
    }
    P_SECTION("answers");
    g_answer = 1;
    one("yes", ERROR_DISK_FULL, REPORT_LOCK, (ULONG)lock, NULL);
    g_answer = 0;
    one("no", ERROR_DISK_FULL, REPORT_LOCK, (ULONG)lock, NULL);
    g_answer = -1;
    one("inserted", ERROR_DISK_FULL, REPORT_LOCK, (ULONG)lock, NULL);
    P_SECTION("the device's port, too");
    one("volume", ABORT_BUSY, REPORT_VOLUME, (ULONG)MKBADDR(vol), ram);
    one("lock", ABORT_BUSY, REPORT_LOCK, (ULONG)lock, ram);
    one("insert", ABORT_BUSY, REPORT_INSERT, (ULONG)"S12b:", ram);
    one("no lock", ERROR_DISK_FULL, REPORT_LOCK, 0, ram);
    one("lock", ERROR_DEVICE_NOT_MOUNTED, REPORT_LOCK, (ULONG)lock, ram);
    one("volume", ERROR_DEVICE_NOT_MOUNTED, REPORT_VOLUME, (ULONG)MKBADDR(vol), ram);
    one("insert", ERROR_DEVICE_NOT_MOUNTED, REPORT_INSERT, (ULONG)"S12b:", ram);
    one("task", ERROR_DISK_FULL, REPORT_TASK, 0, ram);
    one("task, no port", ERROR_NO_DISK, REPORT_TASK, 0, NULL);
    one("task, DF0", ERROR_NO_DISK, REPORT_TASK, 0, DeviceProc((STRPTR)"DF0:"));
    P_SECTION("pr_WindowPtr -1, other errors");
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;
    one("lock", ERROR_DISK_FULL, REPORT_LOCK, (ULONG)lock, NULL);
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = NULL;
    one("lock", ERROR_OBJECT_NOT_FOUND, REPORT_LOCK, (ULONG)lock, NULL);
    P_SECTION("names");
    g_answer = 0;
    one("no path", ERROR_DEVICE_NOT_MOUNTED, REPORT_INSERT, (ULONG)"S12b:", NULL);
    one("no colon", ERROR_DEVICE_NOT_MOUNTED, REPORT_INSERT, (ULONG)"S12b", NULL);

    SetFunction((struct Library *)IntuitionBase, -588, (ULONG (*)())old);

    Close(fh);
    DeleteFile((STRPTR)"RAM:errreport.tmp");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
