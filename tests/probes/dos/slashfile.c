/* Probe (Task S23): the name of a file with a slash at its end: Lock(), Open(), LoadSeg(), DeleteFile() */
#include "../probe.h"
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static void result(const char *what, const char *name, LONG ok)
{
    LONG err = IoErr();

    probe_s(what);
    probe_ch(' ');
    probe_s(name);
    probe_s(ok ? ": works\n" : ": fails ");
    if (!ok) {
        probe_dec(err);
        probe_ch('\n');
    }
}

static void look(const char *name)
{
    BPTR b;

    b = Lock((STRPTR)name, SHARED_LOCK);
    result("Lock()", name, b);
    UnLock(b);
    b = Open((STRPTR)name, MODE_OLDFILE);
    result("Open(MODE_OLDFILE)", name, b);
    if (b)
        Close(b);
    b = Open((STRPTR)name, MODE_READWRITE);
    result("Open(MODE_READWRITE)", name, b);
    if (b)
        Close(b);
    b = LoadSeg((STRPTR)name);
    result("LoadSeg()", name, b);
    if (b)
        UnLoadSeg(b);
}

int main(void)
{
    BPTR b;

    b = Open((STRPTR)"RAM:slashfile", MODE_NEWFILE);
    Write(b, (APTR)"x", 1);
    Close(b);
    UnLock(CreateDir((STRPTR)"RAM:slashdir"));
    look("RAM:slashfile");
    look("RAM:slashfile/");
    look("RAM:slashfile//");
    look("RAM:slashdir/");
    look("RAM:slashnone/");
    look("C:Date/");
    b = Open((STRPTR)"RAM:slashnew/", MODE_NEWFILE);
    result("Open(MODE_NEWFILE)", "RAM:slashnew/", b);
    if (b)
        Close(b);
    b = Open((STRPTR)"RAM:slashfile/", MODE_NEWFILE);
    result("Open(MODE_NEWFILE)", "RAM:slashfile/", b);
    if (b)
        Close(b);
    result("DeleteFile()", "RAM:slashfile/", DeleteFile((STRPTR)"RAM:slashfile/"));
    result("DeleteFile()", "RAM:slashdir/", DeleteFile((STRPTR)"RAM:slashdir/"));
    DeleteFile((STRPTR)"RAM:slashfile");
    DeleteFile((STRPTR)"RAM:slashdir");
    DeleteFile((STRPTR)"RAM:slashnew");
    return 0;
}
