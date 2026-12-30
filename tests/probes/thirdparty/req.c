/*
 * Probe: req.library by Colin Fox and Bruce Dawson, from an application's drawer
 * (on the reference it is added to LIBS: for this run).
 * rdd: app library ADPro/req.library
 * - it is loaded once, however often it is opened, and not for a version that
 *   it does not have; which libraries it brings with it;
 * - closed by everybody it is expunged when memory runs out.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define LIBNAME "req.library"

static struct Library *in_list(const char *name)
{
    struct Library *lib;

    Forbid();
    lib = (struct Library *)FindName(&SysBase->LibList, (STRPTR)name);
    Permit();
    return lib;
}

int main(void)
{
    struct Library *req, *again;

    P_SECTION("open");
    P_NULL("version 99", OpenLibrary((STRPTR)LIBNAME, 99));
    P_NULL("in the list", in_list(LIBNAME));
    req = OpenLibrary((STRPTR)LIBNAME, 0);
    P_NULL(LIBNAME, req);
    if (!req)
        return 20;
    P_LONG("version", req->lib_Version);
    P_LONG("revision", req->lib_Revision);
    P_LONG("open count", req->lib_OpenCnt);
    P_NULL("rexxsyslib.library", in_list("rexxsyslib.library"));
    again = OpenLibrary((STRPTR)LIBNAME, 1);
    P_BOOL("the same base", again == req);
    P_LONG("open count", req->lib_OpenCnt);
    if (again)
        CloseLibrary(again);
    P_LONG("open count", req->lib_OpenCnt);

    P_SECTION("end");
    CloseLibrary(req);
    P_NULL("too large", AllocMem(0x7ffffff0, MEMF_ANY));    /* expunges what is closed */
    P_NULL("in the list", in_list(LIBNAME));
    return 0;
}
