/* Probe (Task S23): a slash at the end of a name, for the calls that make, move
 * and change things, on two volumes' drawers */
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

static void make_file(const char *name)
{
    BPTR b = Open((STRPTR)name, MODE_NEWFILE);

    if (b) {
        Write(b, (APTR)"abc", 3);
        Close(b);
    }
}

static BOOL there(const char *name)
{
    BPTR b = Lock((STRPTR)name, SHARED_LOCK);

    UnLock(b);
    return b != 0;
}

static void opens(const char *what, const char *name, LONG mode)
{
    BPTR b = Open((STRPTR)name, mode);

    result(what, name, b);
    if (b)
        Close(b);
}

static void creates(const char *name)
{
    BPTR b = CreateDir((STRPTR)name);

    result("CreateDir", name, b);
    UnLock(b);
}

/* and back again */
static void renames(const char *from, const char *to, const char *old, const char *new)
{
    LONG ok = Rename((STRPTR)from, (STRPTR)to);
    LONG err = IoErr();

    probe_s(from);
    probe_s(" -> ");
    SetIoErr(err);
    result("Rename", to, ok);
    if (there(new) && !there(old))
        Rename((STRPTR)new, (STRPTR)old);
}

static void table(const char *drawer)
{
    static const char *made[] = {"d/in", "d/sub", "f/x", "f", "d", "g", "e", "n", "h", NULL};
    BPTR lock = Lock((STRPTR)drawer, SHARED_LOCK), lock2, old;
    int i;

    P_SECTION(drawer);
    if (!lock)
        return;
    old = CurrentDir(lock);
    make_file("f");
    UnLock(CreateDir((STRPTR)"d"));
    make_file("d/in");
    opens("old", "d", MODE_OLDFILE);
    opens("rw ", "d", MODE_READWRITE);
    opens("new", "d", MODE_NEWFILE);
    opens("old", "d/", MODE_OLDFILE);
    opens("rw ", "d/", MODE_READWRITE);
    opens("new", "d/", MODE_NEWFILE);
    opens("old", "d/in/", MODE_OLDFILE);
    opens("new", "f/", MODE_NEWFILE);
    opens("new", "f/x/", MODE_NEWFILE);
    opens("old", "f/x", MODE_OLDFILE);
    opens("rw ", "f/x", MODE_READWRITE);
    opens("new", "f/x", MODE_NEWFILE);
    opens("old", "f/x/y", MODE_OLDFILE);
    opens("old", "f/x/", MODE_OLDFILE);
    opens("old", "none/x", MODE_OLDFILE);
    opens("new", "none/x", MODE_NEWFILE);
    opens("old", "none", MODE_OLDFILE);
    opens("old", "f//f", MODE_OLDFILE);
    opens("rw ", "n/", MODE_READWRITE);
    opens("new", "n/", MODE_NEWFILE);
    result("Lock", "n", there("n"));
    result("Lock", "f/x", there("f/x"));
    result("Lock", "f/x/y", there("f/x/y"));
    creates("e/");
    result("Lock", "e", there("e"));
    creates("d/");
    creates("d");
    creates("f/");
    creates("f/x");
    creates("none/x");
    creates("none/x/");
    creates("f/x/");
    renames("f/", "g", "f", "g");
    renames("f", "g/", "f", "g");
    renames("f", "f/", "f", "g");
    renames("f/", "g/", "f", "g");
    renames("none/", "g", "f", "g");
    renames("f/x", "g", "f", "g");
    renames("f", "none/x", "f", "g");
    renames("d/", "h", "d", "h");
    renames("d", "h/", "d", "h");
    make_file("g");
    renames("f", "g/", "f", "n");
    renames("d", "g/", "d", "n");
    renames("d", "d/", "d", "n");
    renames("g/", "d/", "g", "n");
    renames("d/", "f/", "d", "n");
    renames("f/", "f", "f", "n");
    result("Lock", "f", there("f"));
    result("SetProtection", "f/", SetProtection((STRPTR)"f/", 0));
    result("SetComment", "f/", SetComment((STRPTR)"f/", (STRPTR)"c"));
    result("DeleteFile", "f/x", DeleteFile((STRPTR)"f/x"));
    renames("f", "d/", "f", "d/f");
    UnLock(CreateDir((STRPTR)"d/sub"));
    lock2 = Lock((STRPTR)"d/sub", SHARED_LOCK);
    CurrentDir(lock2);
    opens("new", "", MODE_NEWFILE);
    opens("new", "/", MODE_NEWFILE);
    opens("new", "//f", MODE_NEWFILE);
    opens("new", "//f/", MODE_NEWFILE);
    creates("");
    creates("/");
    creates("//d/");
    creates("//none/");
    CurrentDir(lock);
    UnLock(lock2);
    for (i = 0; made[i]; i++)
        DeleteFile((STRPTR)made[i]);
    CurrentDir(old);
    UnLock(lock);
}

int main(void)
{
    table("RAM:");
    table("SYS:Prefs");
    return 0;
}
