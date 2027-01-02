/*
 * WakeHost <drive>:    looks at the drive every two seconds, in the background, until the
 *                      machine is stopped.
 * For tests on the reference: FS-UAE loses the answer of a host directory at times, and who
 * waits for it, a program or the agent, stands still until the next access by anybody.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include <string.h>

extern struct DosLibrary *DOSBase;

static LONG in_background(CONST_STRPTR command)
{
    return SystemTags(command,
                      SYS_Asynch, TRUE,
                      SYS_Input, Open((CONST_STRPTR)"NIL:", MODE_OLDFILE),
                      SYS_Output, Open((CONST_STRPTR)"NIL:", MODE_NEWFILE),
                      TAG_END);
}

int main(int argc, char **argv)
{
    static char command[200];
    BPTR lock;

    if (argc < 2)
        return RETURN_OK;
    if (argc == 2) {            /* the same program again, with one more argument */
        if (!GetProgramName((STRPTR)command, sizeof(command) - 80) || strlen(argv[1]) > 60)
            return RETURN_FAIL;
        strcat(command, " ");
        strcat(command, argv[1]);
        strcat(command, " loop");
        return in_background((CONST_STRPTR)command) ? RETURN_FAIL : RETURN_OK;
    }
    for (;;) {
        Delay(100);
        if ((lock = Lock((CONST_STRPTR)argv[1], SHARED_LOCK)))
            UnLock(lock);
    }
}
