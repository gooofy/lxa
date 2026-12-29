/*
 * Runs a program from a shell, behind other commands (`start.before` in an
 * app's manifest):  RunScript <command>;;<command>;;...
 *
 * lxa and the reference start one program, which has no shell around it: no
 * path to its other programs, and no way to start one of them beside it.  This
 * one writes the commands into a command file and has the shell execute it.  It
 * ends with the last command.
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

#define SCRIPT "T:RunScript"

int main(void)
{
    char *p = (char *)GetArgStr();
    BPTR file;
    LONG rc;

    if (!*p || *p == '\n')
    {
        PutStr((STRPTR)"usage: RunScript <command>;;<command>;;...\n");
        return RETURN_WARN;
    }
    file = Open((STRPTR)SCRIPT, MODE_NEWFILE);
    if (!file)
    {
        PrintFault(IoErr(), (STRPTR)SCRIPT);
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
        PrintFault(IoErr(), (STRPTR)SCRIPT);
        return RETURN_FAIL;
    }
    /* no SYS_Asynch: input and output stay this program's */
    rc = SystemTags((STRPTR)"Execute " SCRIPT, SYS_UserShell, TRUE, TAG_DONE);
    return rc < 0 ? RETURN_FAIL : rc;
}
