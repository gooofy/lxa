/*
 * Probe: reqtools.library by Nico François and Magnus Holmgren, from an
 * application's drawer (on the reference it is added to LIBS: for this run).
 * rdd: app library FontView/Libs/reqtools.library
 * - it is loaded once, however often it is opened, and not for a version that
 *   it does not have;
 * - it makes and frees its requester structures;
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

#define LIBNAME "reqtools.library"

/* offsets and registers: ReqTools' fd/reqtools_lib.fd */
static struct Library *RTBase = NULL;

static APTR alloc_request(ULONG type)
{
    register ULONG d0 __asm("d0") = type;
    register APTR a0 __asm("a0") = NULL;
    register struct Library *a6 __asm("a6") = RTBase;
    __asm volatile("jsr -30(a6)" : "+r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    return (APTR)d0;
}

static void free_request(APTR req)
{
    register APTR a1 __asm("a1") = req;
    register struct Library *a6 __asm("a6") = RTBase;
    __asm volatile("jsr -36(a6)" : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory");
}

static struct Library *in_list(void)
{
    struct Library *lib;

    Forbid();
    lib = (struct Library *)FindName(&SysBase->LibList, (STRPTR)LIBNAME);
    Permit();
    return lib;
}

int main(void)
{
    static const char *types[] = { "file", "requester", "font", "screen mode" };
    struct Library *again;
    int i;

    P_SECTION("open");
    P_NULL("version 99", OpenLibrary((STRPTR)LIBNAME, 99));
    P_NULL("in the list", in_list());
    RTBase = OpenLibrary((STRPTR)LIBNAME, 38);
    P_NULL(LIBNAME, RTBase);
    if (!RTBase)
        return 20;
    P_BOOL("version 38 or later", RTBase->lib_Version >= 38);
    P_LONG("open count", RTBase->lib_OpenCnt);
    again = OpenLibrary((STRPTR)LIBNAME, 0);
    P_BOOL("the same base", again == RTBase);
    P_LONG("open count", RTBase->lib_OpenCnt);
    if (again)
        CloseLibrary(again);
    P_LONG("open count", RTBase->lib_OpenCnt);

    P_SECTION("requesters");
    for (i = 0; i < 4; i++) {
        APTR req = alloc_request(i);

        P_NULL(types[i], req);
        if (req)
            free_request(req);
    }

    P_SECTION("end");
    CloseLibrary(RTBase);
    P_NULL("too large", AllocMem(0x7ffffff0, MEMF_ANY));    /* expunges what is closed */
    P_NULL("in the list", in_list());
    return 0;
}
