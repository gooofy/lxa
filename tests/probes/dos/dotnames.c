/*
 * Probe (Phase 282): "." and ".." in a path are names like any other, the
 * parent directory is an empty component ("/", "a//b"), and nothing leads
 * above the root of a volume.
 *
 * In RAM:, whose handler can store such names; 3.1's disk file system gives
 * the same answers (tried on a RAD: disk).  SYS: is only read, and not asked
 * for names above its root: on the reference it is a directory of the
 * emulator, which stays in the root there.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static void call(const char *what, const char *name)
{
    probe_s(what);
    probe_s(" \"");
    probe_s(name);
    probe_s("\" = ");
}

static void result(LONG ok)
{
    LONG err = IoErr();

    probe_s(ok ? "ok" : "error ");
    if (!ok)
        probe_dec(err);
    probe_ch('\n');
}

static void lock(const char *name)
{
    char buf[256];
    BPTR l;

    call("Lock", name);
    l = Lock((STRPTR)name, SHARED_LOCK);
    if (!l) {
        result(0);
        return;
    }
    probe_s(NameFromLock(l, (STRPTR)buf, sizeof(buf)) ? buf : "?");
    probe_ch('\n');
    UnLock(l);
}

static void parents(const char *name)
{
    char buf[256];
    BPTR l = Lock((STRPTR)name, SHARED_LOCK), p;

    call("from", name);
    while (l) {
        probe_s(NameFromLock(l, (STRPTR)buf, sizeof(buf)) ? buf : "?");
        probe_s(", ");
        p = ParentDir(l);
        UnLock(l);
        l = p;
    }
    probe_s("none\n");
}

static void open(const char *name, LONG mode)
{
    BPTR f;

    call(mode == MODE_OLDFILE ? "Open" : mode == MODE_NEWFILE ? "Open new" : "Open r/w", name);
    f = Open((STRPTR)name, mode);
    result(f != 0);
    if (f)
        Close(f);
}

static void makedir(const char *name)
{
    BPTR l;

    call("CreateDir", name);
    l = CreateDir((STRPTR)name);
    result(l != 0);
    UnLock(l);
}

static void rename(const char *from, const char *to)
{
    call("Rename", from);
    probe_s("to \"");
    probe_s(to);
    probe_s("\" = ");
    result(Rename((STRPTR)from, (STRPTR)to));
}

static void delete(const char *name)
{
    call("DeleteFile", name);
    result(DeleteFile((STRPTR)name));
}

static void rest(const char *name)
{
    struct DateStamp ds = {5000, 60, 0};
    char buf[128];

    call("SetProtection", name);
    result(SetProtection((STRPTR)name, 0));
    call("SetComment", name);
    result(SetComment((STRPTR)name, (STRPTR)"dots"));
    call("SetFileDate", name);
    result(SetFileDate((STRPTR)name, &ds));
    call("GetVar", name);
    result(GetVar((STRPTR)name, (STRPTR)buf, sizeof(buf), GVF_GLOBAL_ONLY) >= 0);
    call("LoadSeg", name);
    {
        BPTR seg = LoadSeg((STRPTR)name);
        result(seg != 0);
        if (seg)
            UnLoadSeg(seg);
    }
}

static void list(const char *name)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)name, SHARED_LOCK);
    LONG n = 0, dots = 0;

    if (l && fib && Examine(l, fib))
        while (ExNext(l, fib)) {
            n++;
            dots += fib->fib_FileName[0] == '.';
        }
    UnLock(l);
    FreeDosObject(DOS_FIB, fib);
    call("entries of", name);
    probe_dec(n);
    probe_s(", with a dot in front ");
    probe_dec(dots);
    probe_ch('\n');
}

int main(void)
{
    BPTR cur, old;

    UnLock(CreateDir((STRPTR)"RAM:dots"));
    UnLock(CreateDir((STRPTR)"RAM:dots/a"));
    UnLock(CreateDir((STRPTR)"RAM:dots/b"));
    open("RAM:dots/f", MODE_NEWFILE);

    probe_s("-- SYS:\n");
    lock("SYS:.");
    lock("SYS:..");
    lock("SYS:C/.");
    lock("SYS:C/..");
    lock("SYS:C/../S");
    lock("SYS:./S");
    lock("SYS:../../S");
    lock("SYS:C/");
    lock("SYS:C//");
    lock("SYS:C//S");
    lock("SYS:nodir//S");
    open("SYS:../S/Startup-Sequence", MODE_OLDFILE);
    open("SYS:C/../S/Startup-Sequence", MODE_OLDFILE);
    open("SYS:C//S/Startup-Sequence", MODE_OLDFILE);

    probe_s("-- RAM:\n");
    lock("RAM:.");
    lock("RAM:..");
    lock("RAM:/");
    lock("RAM:/dots");
    lock("RAM:dots/..");
    lock("RAM:dots/../dots");
    lock("RAM:dots/a//b");
    lock("RAM:dots/a/");
    lock("RAM:dots/a///dots/f");
    lock("RAM:dots/a////dots/f");
    lock("RAM:dots/f/");
    lock("RAM:dots/f//a");
    lock("RAM:dots/none//a");

    probe_s("-- an assign is a drawer of its volume\n");
    AssignLock((STRPTR)"DOTS", Lock((STRPTR)"RAM:dots/a", SHARED_LOCK));
    lock("DOTS:");
    lock("DOTS:..");
    lock("DOTS:/");
    lock("DOTS:/b");
    lock("DOTS://dots/f");
    lock("DOTS:///");
    lock("DOTS:///dots");
    AssignLock((STRPTR)"DOTS", 0);

    probe_s("-- ParentDir\n");
    parents("RAM:dots/a//b");
    parents("RAM:dots/a//b//f");

    probe_s("-- current directory RAM:dots/a\n");
    cur = Lock((STRPTR)"RAM:dots/a", SHARED_LOCK);
    old = CurrentDir(cur);
    lock(".");
    lock("..");
    lock("../b");
    lock("./../b");
    lock("/");
    lock("/b");
    lock("/b//f");
    lock("//");
    lock("///");
    lock("////dots");
    lock("/../dots");
    open("../f", MODE_OLDFILE);
    open("/f", MODE_OLDFILE);

    probe_s("-- no current directory\n");
    CurrentDir(0);
    lock("S");
    lock("..");
    lock("../S");
    lock("C//S");
    open("tmp/nothing", MODE_OLDFILE);
    CurrentDir(cur);

    probe_s("-- nothing has such a name\n");
    open("..", MODE_OLDFILE);
    open("RAM:dots/../f", MODE_OLDFILE);
    open("RAM:dots/../new", MODE_NEWFILE);
    open("RAM:dots/../new", MODE_READWRITE);
    open("RAM:/new", MODE_NEWFILE);
    makedir("RAM:dots/../new");
    makedir("RAM:/new");
    rename("RAM:dots/../f", "RAM:dots/g");
    rename("RAM:dots/f", "RAM:dots/../g");
    rename("RAM:dots/f", "RAM:/g");
    rename("RAM:dots/f", "/../g");
    delete("RAM:dots/../f");
    delete("RAM:/dots");
    delete("..");
    rest("RAM:dots/../f");
    rest("..");
    list("RAM:dots");

    probe_s("-- until something has it\n");
    makedir("..");
    lock("..");
    lock("../b");
    lock("RAM:dots/a/..");
    open("../f", MODE_OLDFILE);
    open("../f", MODE_NEWFILE);
    lock("../f");
    lock("..//");
    list("");
    delete("..");
    delete("../f");
    delete("..");
    open(".", MODE_NEWFILE);
    lock(".");
    rename(".", "..");
    lock("..");
    lock(".");
    rename("/f", ".");
    lock(".");
    list("");
    delete(".");
    delete("..");
    list("");

    CurrentDir(old);
    UnLock(cur);
    DeleteFile((STRPTR)"RAM:dots/g");
    DeleteFile((STRPTR)"RAM:dots/f");
    DeleteFile((STRPTR)"RAM:dots/b");
    DeleteFile((STRPTR)"RAM:dots/a");
    call("DeleteFile", "RAM:dots");
    result(DeleteFile((STRPTR)"RAM:dots"));
    return 0;
}
