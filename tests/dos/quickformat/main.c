/*
 * QuickFormat <drive>: <name>
 *     makes the drive an empty FFS volume, by dos.library alone: for tests on the
 *     reference, where SYS:System/Format did not end once.  The medium must need no
 *     low-level format, such as ramdrive.device's.  Every step is said before it is
 *     done, so that the last line tells which one hangs.
 * For tests only: it does not ask.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;

static void step(CONST_STRPTR what)
{
    PutStr(what);
    Flush(Output());
}

static int failed(void)
{
    PrintFault(IoErr(), (CONST_STRPTR)"QuickFormat");
    return RETURN_FAIL;
}

int main(int argc, char **argv)
{
    LONG formatted, error;

    if (argc != 3)
        return RETURN_FAIL;
    step((CONST_STRPTR)"inhibit\n");
    if (!Inhibit((CONST_STRPTR)argv[1], DOSTRUE))
        return failed();
    step((CONST_STRPTR)"format\n");
    formatted = Format((CONST_STRPTR)argv[1], (CONST_STRPTR)argv[2], ID_FFS_DISK);
    error = IoErr();
    step((CONST_STRPTR)"release\n");
    if (!Inhibit((CONST_STRPTR)argv[1], DOSFALSE))
        return failed();
    if (!formatted) {
        SetIoErr(error);
        return failed();
    }
    step((CONST_STRPTR)"done\n");
    return RETURN_OK;
}
