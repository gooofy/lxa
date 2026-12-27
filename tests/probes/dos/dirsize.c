/*
 * Probe: fib_Size and fib_NumBlocks of drawers and files, by Examine(),
 * ExNext() and ExAll() in RAM:, and of the root of a volume.
 */
#include <dos/dos.h>
#include <dos/exall.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static struct FileInfoBlock *fib;

static void show(const char *what, BOOL blocks)
{
    probe_s(what);
    probe_s(": size ");
    probe_dec(fib->fib_Size);
    if (blocks) {
        probe_s(" blocks ");
        probe_dec(fib->fib_NumBlocks);
    }
    probe_ch('\n');
}

static void drawer(const char *path)
{
    BPTR lock, old, fh;
    static ULONG buf[300];
    struct ExAllControl *eac;
    struct ExAllData *ed;
    static const char *names[] = { "empty", "f1", "f1024", "f1025" };
    static const LONG sizes[] = { 0, 1, 1024, 1025 };
    LONG more;
    WORD i;

    P_SECTION(path);
    lock = CreateDir((STRPTR)path);
    if (!lock) {
        P_LONG("CreateDir", IoErr());
        return;
    }
    UnLock(lock);
    lock = Lock((STRPTR)path, SHARED_LOCK);
    old = CurrentDir(lock);
    UnLock(CreateDir((STRPTR)"sub"));
    for (i = 0; i < 4; i++)
        if ((fh = Open((STRPTR)names[i], MODE_NEWFILE))) {
            Write(fh, buf, sizes[i]);
            Close(fh);
        }
    if (Examine(lock, fib))
        show("Examine", TRUE);
    while (ExNext(lock, fib)) {
        probe_s("ExNext ");
        show(fib->fib_FileName, TRUE);
    }
    if ((eac = (struct ExAllControl *)AllocDosObject(DOS_EXALLCONTROL, NULL))) {
        eac->eac_LastKey = 0;
        do {
            more = ExAll(lock, (struct ExAllData *)buf, sizeof(buf), ED_SIZE, eac);
            for (ed = eac->eac_Entries ? (struct ExAllData *)buf : NULL; ed; ed = ed->ed_Next)
            {
                probe_s("ExAll ");
                P_LONG(ed->ed_Name, ed->ed_Size);
            }
        } while (more);
        FreeDosObject(DOS_EXALLCONTROL, eac);
    }
    for (i = 0; i < 4; i++)
        DeleteFile((STRPTR)names[i]);
    DeleteFile((STRPTR)"sub");
    CurrentDir(old);
    UnLock(lock);
    DeleteFile((STRPTR)path);
}

int main(void)
{
    static const char *roots[] = { "RAM:", "SYS:" };
    WORD i;
    BPTR lock;

    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    if (!fib)
        return 0;
    drawer("RAM:dirsize");
    P_SECTION("roots");
    for (i = 0; i < 2; i++)
        if ((lock = Lock((STRPTR)roots[i], SHARED_LOCK))) {
            if (Examine(lock, fib))
                show(roots[i], FALSE);
            UnLock(lock);
        }
    FreeDosObject(DOS_FIB, fib);
    return 0;
}
