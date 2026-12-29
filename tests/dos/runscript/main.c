/*
 * Runs a program from a shell, behind other commands (`start.before` in an
 * app's manifest):  RunScript <command>;;<command>;;...
 *
 * lxa and the reference start one program, which has no shell around it: no
 * path to its other programs, and no way to start one of them beside it.  This
 * one writes the commands into a command file and has the shell execute it.  It
 * ends with the last command.  The file is in RAM:, which every lxa has for
 * itself (T: is in the home they share), and named after the task.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

int main(void)
{
    char *p = (char *)GetArgStr();
    char command[40], *script = command + 8;    /* behind "Execute " */
    LONG task = (LONG)FindTask(NULL);
    BPTR file;
    LONG rc;

    if (!*p || *p == '\n')
    {
        PutStr((STRPTR)"usage: RunScript <command>;;<command>;;...\n");
        return RETURN_WARN;
    }
    RawDoFmt((STRPTR)"Execute RAM:RunScript-%lx", &task, (void (*)())"\x16\xc0\x4e\x75", command);
    file = Open((STRPTR)script, MODE_NEWFILE);
    if (!file)
    {
        PrintFault(IoErr(), (STRPTR)script);
        return RETURN_FAIL;
    }
    for (; *p && *p != '\n'; p++)
    {
        if (p[0] == ';' && p[1] == ';')
        {
            FPutC(file, '\n');
            p++;
        }
        else
            FPutC(file, (UBYTE)*p);
    }
    FPutC(file, '\n');
    if (!Close(file))
    {
        PrintFault(IoErr(), (STRPTR)script);
        return RETURN_FAIL;
    }
    /* no SYS_Asynch: input and output stay this program's */
    rc = SystemTags((STRPTR)command, SYS_UserShell, TRUE, TAG_DONE);
    DeleteFile((STRPTR)script);
    return rc < 0 ? RETURN_FAIL : rc;
}
