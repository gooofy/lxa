/*
 * STACK command - display or set the stack size
 *
 * Template: SIZE/N
 *
 * On AmigaOS 3.1 Stack is a command of the shell itself (cmd_stack() in
 * sys/System/Shell.c); this file does and says the same.
 */

#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;

int main(int argc, char **argv)
{
    struct CommandLineInterface *cli = Cli();
    LONG *size = NULL;
    struct RDArgs *rdargs;
    LONG rc = RETURN_OK;

    if (!cli)                           /* not started from a shell: there is nothing to set */
        return RETURN_FAIL;
    rdargs = ReadArgs((STRPTR)"SIZE/N", (LONG *)&size, NULL);
    if (!rdargs) {
        LONG err = IoErr();
        PrintFault(err, NULL);
        SetIoErr(err);
        return RETURN_ERROR;
    }
    if (!size) {
        Printf((STRPTR)"Current stack size is %ld bytes\n", cli->cli_DefaultStack * 4);
    } else if (*size < 1600) {
        PutStr((STRPTR)"Requested size too small\n");
        rc = RETURN_ERROR;
    } else {
        cli->cli_DefaultStack = *size / 4;
    }
    FreeArgs(rdargs);
    return rc;
}
