/*
 * Probe (Phase 282): the root of a volume cannot be renamed, moved or
 * deleted, whatever name leads to it.  A drawer an assign or a lock stands
 * for can be renamed (both go with it) and moved in its volume, not deleted.
 * Nothing moves to another volume.
 *
 * In RAM:, whose handler can do all that.  With an argument, a formatted
 * disk ("roots RAD:"): 3.1's disk file system gives the same answers except
 * for the error when a root, or "x/", is deleted.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static const char *s_vol = "RAM:";

static const char *full(const char *name, char *buf)
{
    /* "%x" is x on the volume under test */
    if (*name != '%')
        return name;
    strcpy(buf, s_vol);
    strcat(buf, name + 1);
    return buf;
}

static void result(LONG ok)
{
    LONG err = IoErr();

    probe_s(ok ? "ok" : "error ");
    if (!ok)
        probe_dec(err);
    probe_ch('\n');
}

static void rename(const char *from, const char *to)
{
    char a[128], b[128];

    probe_s("Rename \"");
    probe_s(from);
    probe_s("\" to \"");
    probe_s(to);
    probe_s("\" = ");
    result(Rename((STRPTR)full(from, a), (STRPTR)full(to, b)));
}

static void delete(const char *name)
{
    char a[128];

    probe_s("DeleteFile \"");
    probe_s(name);
    probe_s("\" = ");
    result(DeleteFile((STRPTR)full(name, a)));
}

static void where(const char *what, BPTR l)
{
    char buf[256];

    probe_s(what);
    probe_s(" is ");
    if (l && NameFromLock(l, (STRPTR)buf, sizeof(buf)))
        probe_s(strchr(buf, ':') + 1);
    else
        probe_s("nothing");
    probe_ch('\n');
}

static void lock(const char *name)
{
    char a[128];
    BPTR l = Lock((STRPTR)full(name, a), SHARED_LOCK);

    where(name, l);
    UnLock(l);
}

static void makedir(const char *name)
{
    char a[128];

    UnLock(CreateDir((STRPTR)full(name, a)));
}

static void makefile(const char *name)
{
    char a[128];
    BPTR f = Open((STRPTR)full(name, a), MODE_NEWFILE);

    if (f)
        Close(f);
}

static BPTR getlock(const char *name)
{
    char a[128];

    return Lock((STRPTR)full(name, a), SHARED_LOCK);
}

int main(int argc, char **argv)
{
    BPTR l, l2, old, f;
    char buf[128];

    if (argc > 1)
        s_vol = argv[1];
    makedir("%roots");
    makedir("%roots/a");
    makedir("%roots/a/sub");
    makedir("%roots/b");
    makefile("%roots/f");
    makefile("%roots/a/sub/x");

    P_SECTION("the root of a volume");
    rename("%", "%roots/moved");
    rename("%", "%moved");
    rename("%", "%");
    rename("%roots/", "%moved/");
    rename("%moved", "%roots");
    rename("%roots//", "%roots/moved");
    rename("%roots/a//b//", "%moved");
    rename("%roots/f", "%");
    rename("%roots/f", "%roots//");
    delete("%");
    delete("%roots//");
    delete("%roots/");
    old = CurrentDir(l = getlock("%"));
    rename("", "moved");
    rename("", "roots/moved");
    rename(":", "moved");
    rename("roots//", "moved");
    delete("");
    delete(":");
    delete("roots//");
    CurrentDir(old);
    UnLock(l);
    lock("%roots/f");

    P_SECTION("another volume");
    rename("%", "SYS:moved");
    rename("SYS:", "%moved");
    rename("%roots/f", "SYS:roots-f");
    rename("%roots/a", "SYS:roots-a");
    rename("%none", "SYS:roots-f");
    rename("%roots/f", "SYS:C");
    rename("%roots/f", "%none/f");
    rename("%roots/f", "%roots/f/g");
    lock("%roots/f");

    P_SECTION("the drawer of an assign");
    AssignLock((STRPTR)"ROOTS", getlock("%roots/a"));
    delete("ROOTS:");
    delete("%roots/a");
    makedir("%roots/empty");
    AssignLock((STRPTR)"EMPTY", getlock("%roots/empty"));
    delete("EMPTY:");
    delete("%roots/empty");
    AssignLock((STRPTR)"EMPTY", 0);
    delete("%roots/empty");
    rename("ROOTS:", "%roots/c");
    lock("ROOTS:");
    lock("ROOTS:sub/x");
    lock("%roots/a");
    lock("%roots/c");
    rename("%roots/c", "%roots/a");
    lock("ROOTS:");
    rename("ROOTS:sub//", "%roots/b/a");
    lock("ROOTS:");
    rename("ROOTS:", "ROOTS:sub/a");
    rename("ROOTS:", "ROOTS:/a2");
    lock("ROOTS:");
    rename("ROOTS:sub", "ROOTS:/sub");
    lock("ROOTS:/sub/x");
    rename("%roots/b", "%roots/d");
    lock("ROOTS:");
    rename("ROOTS:/sub", "ROOTS:sub");
    rename("%roots/a", "%roots/d/a");
    lock("ROOTS:");
    lock("ROOTS:/a/sub/x");
    rename("%roots/d", "%roots/b");
    lock("ROOTS:");
    lock("ROOTS:sub//");
    rename("%roots/b/a", "%roots/a");
    lock("ROOTS:");
    AssignLock((STRPTR)"ROOTS", 0);

    P_SECTION("a lock and an open file go along");
    l = getlock("%roots/a");
    l2 = getlock("%roots/a/sub/x");
    f = Open((STRPTR)full("%roots/a/sub/x", buf), MODE_OLDFILE);
    old = CurrentDir(l);
    rename("%roots/a", "%roots/b/e");
    where("the lock", l);
    where("the lock on a file in it", l2);
    lock("sub/x");
    lock("/");
    makefile("new");
    lock("%roots/b/e/new");
    delete("new");
    if (f) {
        BPTR p = ParentOfFH(f);

        where("the open file's drawer", p);
        UnLock(p);
        Close(f);
    }
    rename("", "/g");
    rename("/e", "/g");
    where("the lock", l);
    delete("");
    delete("%roots/b/g");
    delete("sub/x");
    delete("sub");
    delete("");
    delete("/g");
    CurrentDir(old);
    UnLock(l);
    delete("%roots/b/g/sub/x");
    UnLock(l2);
    delete("%roots/b/g/sub/x");
    delete("%roots/b/g/sub");
    delete("%roots/b/g");
    delete("%roots/b");
    delete("%roots/f");
    delete("%roots");
    return 0;
}
