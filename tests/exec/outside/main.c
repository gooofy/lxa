/*
 * Outside FILE ... : opens lxa's libraries and devices, whose files are named, and calls
 * the reserved vector of the libraries.  On lxa all of them open; on another system those
 * that are nothing without lxa refuse, and no other makes a call to lxa's host, which is
 * an illegal instruction there (tests/rdd/test_disklibs.py).
 *
 * Outside USERDATA gives input.device's task a tc_UserData for good, as another Kickstart
 * may have one: it tells nothing about what the task does.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/libraries.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static LONG reserved(struct Library *library)
{
    register struct Library *a6 __asm("a6") = library;
    register LONG d0 __asm("d0");

    __asm__ volatile("jsr -24(a6)" : "=r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return d0;
}

int main(int argc, char **argv)
{
    struct MsgPort *port = CreateMsgPort();
    /* as large as any device's request */
    struct IORequest *io = CreateIORequest(port, 256);
    struct Library *library;
    LONG i;

    if (!io)
        return 20;
    if (argc == 2 && !strcmp(argv[1], "USERDATA")) {
        FindTask((STRPTR)"input.device")->tc_UserData = SysBase;
        PutStr((STRPTR)"set\n");
        return 0;
    }
    for (i = 1; i < argc; i++) {
        const char *result = "refuses";
        ULONG args[2];

        args[0] = (ULONG)argv[i];
        VPrintf((STRPTR)"%s ", args);
        Flush(Output());
        if (strstr(argv[i], ".device")) {
            if (!OpenDevice((STRPTR)argv[i], 0, io, 0)) {
                CloseDevice(io);
                result = "opens";
            }
        } else if ((library = OpenLibrary((STRPTR)argv[i], 0))) {
            result = reserved(library) ? "opens, its reserved vector returns something" : "opens";
            CloseLibrary(library);
        }
        args[0] = (ULONG)result;
        VPrintf((STRPTR)"%s\n", args);
    }
    PutStr((STRPTR)"all\n");
    DeleteIORequest(io);
    DeleteMsgPort(port);
    return 0;
}
