/* A shell window with options, for scenario shellwindow (Task S23).  The program itself stays:
 * a scenario ends with its program. */
#include <exec/types.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

int main(void)
{
    static const char *const lines[] = {
        "MakeDir RAM:letters", "MakeDir RAM:letters/old",
        "NewShell \"con:0/100/500/130/Letters/close/wait/nodepth\""
    };
    int i;

    for (i = 0; i < 3; i++)
        if (SystemTags((STRPTR)lines[i], TAG_DONE))
            return 20;
    Wait(SIGBREAKF_CTRL_C);
    return 0;
}
