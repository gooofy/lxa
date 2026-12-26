/*
 * Probe (Phase 276): names with a leading '/' when the current directory is
 * the root of a volume, which has no parent.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static void result(const char *what, BPTR ok)
{
    LONG err = IoErr();

    P_LONG(what, ok != 0);
    if (!ok)
        P_LONG("  IoErr", err);
}

int main(void)
{
    BPTR root = Lock((STRPTR)"RAM:", SHARED_LOCK), old, l, f;

    if (!root)
        return 20;
    old = CurrentDir(root);
    f = Open((STRPTR)"rootparent", MODE_NEWFILE);
    if (f)
        Close(f);

    result("Lock(\"/\")", l = Lock((STRPTR)"/", SHARED_LOCK));
    UnLock(l);
    result("Lock(\"/rootparent\")", l = Lock((STRPTR)"/rootparent", SHARED_LOCK));
    UnLock(l);
    result("Open(\"/rootparent\")", f = Open((STRPTR)"/rootparent", MODE_OLDFILE));
    if (f)
        Close(f);
    result("Open(\"/rootparent2\"), new", f = Open((STRPTR)"/rootparent2", MODE_NEWFILE));
    if (f)
        Close(f);
    result("CreateDir(\"/rootparent3\")", l = CreateDir((STRPTR)"/rootparent3"));
    UnLock(l);

    CurrentDir(old);
    UnLock(root);
    DeleteFile((STRPTR)"RAM:rootparent");
    DeleteFile((STRPTR)"RAM:rootparent2");
    DeleteFile((STRPTR)"RAM:rootparent3");
    return 0;
}
