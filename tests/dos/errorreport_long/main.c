/*
 * errorreport_long - ErrorReport() and names that are longer than AmigaOS allows
 * (3.1 writes over its own stack from 19 characters on, probe dos/errlong): lxa cuts them and
 * writes over nothing.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <stdio.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static char text[1024];

static void putch(register char c __asm("d0"), register char **p __asm("a3"))
{
    *(*p)++ = c;
}

static LONG ask(register struct Window *w __asm("a0"), register struct EasyStruct *es __asm("a1"),
                register ULONG *idcmp __asm("a2"), register APTR args __asm("a3"))
{
    char *p = text;

    RawDoFmt((STRPTR)es->es_TextFormat, args, (VOID (*)())putch, &p);
    return 0;
}

static void expect(const char *what, const char *want)
{
    printf("  %s: %s\n", strcmp(text, want) ? "FAIL" : "PASS", what);
    if (strcmp(text, want))
        printf("%s\nnot\n%s\n", text, want);
}

int main(void)
{
    static const UBYTE lengths[] = {97, 98, 107, 108, 200, 255};
    static char name[260], want[1024];
    struct Library *intuition = OpenLibrary((STRPTR)"intuition.library", 39);
    struct MsgPort *port = CreateMsgPort();
    APTR old = SetFunction(intuition, -588, (ULONG (*)())ask);
    WORD i;

    ((struct Process *)FindTask(NULL))->pr_WindowPtr = NULL;
    for (i = 0; i < (WORD)sizeof(lengths); i++)
    {
        int n = lengths[i], cut = n > 107 ? 107 : n;
        struct DosList *dev;

        memset(name, 'x', n);
        name[n] = 0;
        dev = MakeDosEntry((STRPTR)name, DLT_DEVICE);
        if (!dev)
            return 20;
        dev->dol_Task = port;
        AddDosEntry(dev);
        text[0] = 0;
        ErrorReport(ERROR_NO_DISK, REPORT_VOLUME, 0, port);
        sprintf(want, "No disk present\nin device %.*s", cut, name);
        expect("device", want);
        text[0] = 0;
        ErrorReport(ABORT_BUSY, REPORT_VOLUME, 0, port);
        sprintf(want, "You MUST replace volume\nin device %.*s!!!", cut, name);
        expect("busy device", want);
        LockDosList(LDF_DEVICES | LDF_WRITE);
        RemDosEntry(dev);
        UnLockDosList(LDF_DEVICES | LDF_WRITE);
        FreeDosEntry(dev);
        sprintf(text, "%s:x", name);
        strcpy(name, text);
        ErrorReport(ERROR_DEVICE_NOT_MOUNTED, REPORT_INSERT, (ULONG)name, NULL);
        name[n] = 0;
        sprintf(want, "Please insert volume\n%.*s\nin any drive", cut, name);
        expect("volume", want);
    }
    SetFunction(intuition, -588, (ULONG (*)())old);
    DeleteMsgPort(port);
    CloseLibrary(intuition);
    printf("PASS: the end\n");
    return 0;
}
