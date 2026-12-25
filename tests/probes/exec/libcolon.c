/*
 * Probe (Phase 281): names with a second colon.  Only the first one ends a
 * device or volume name on AmigaOS 3.1, also behind PROGDIR:; the rest is
 * for the file system.  So a program that joins "PROGDIR:Classes/" with
 * another "PROGDIR:" name gets NULL from OpenLibrary() at once, and nobody
 * asks for a volume.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"
extern struct ExecBase *SysBase;
#include "liblife/lxaprobe_library.h"

#define LIBNAME "lxaprobe.library"
#define SUBDIR  "T:lxaprobe_dir"

struct IntuitionBase *IntuitionBase;

static volatile LONG done;
static LONG opened, locked, lockErr, read_, readErr;
static const char *g_name;

static void opener(void)
{
    BPTR home = Lock((STRPTR)SUBDIR, SHARED_LOCK);
    BPTR old = SetProgramDir(home), l, fh;
    struct Library *lib;

    lib = OpenLibrary((STRPTR)g_name, 0);
    opened = lib != NULL;
    if (lib)
        CloseLibrary(lib);
    SetProgramDir(old);
    UnLock(home);

    /* the same name for dos: PROGDIR: is not used here */
    if (g_name[0] == 'T') {
        SetIoErr(0);
        l = Lock((STRPTR)g_name, SHARED_LOCK);
        lockErr = l ? 0 : IoErr();
        locked = l != 0;
        if (l)
            UnLock(l);
        fh = Open((STRPTR)g_name, MODE_OLDFILE);
        readErr = fh ? 0 : IoErr();
        read_ = fh != 0;
        if (fh)
            Close(fh);
    }
    Forbid();
    done = 1;
}

static int windows(void)
{
    struct Screen *s = LockPubScreen((STRPTR)"Workbench");
    struct Window *w;
    int n = 0;

    if (!s)
        return 0;
    Forbid();
    for (w = s->FirstWindow; w; w = w->NextWindow)
        n++;
    Permit();
    UnlockPubScreen(NULL, s);
    return n;
}

static BOOL write_lib(const char *path)
{
    BPTR fh = Open((STRPTR)path, MODE_NEWFILE);

    if (!fh)
        return FALSE;
    Write(fh, (APTR)lxaprobe_library, sizeof(lxaprobe_library));
    Close(fh);
    return TRUE;
}

/* the library leaves the memory, so the next name has to load it */
static void expunge(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

int main(void)
{
    static const char *const names[] = {
        "PROGDIR:" LIBNAME,
        "PROGDIR:Classes/abPROGDIR:Classes/",
        "PROGDIR:lxanovol:" LIBNAME,
        "PROGDIR:T:" LIBNAME,
        "PROGDIR::" LIBNAME,
        "T:lxanovol:" LIBNAME,
        "T:T:" LIBNAME,
        "T:lxaprobe_dir/x:" LIBNAME,
    };
    BPTR dir = CreateDir((STRPTR)SUBDIR);
    int i, j, before;

    if (dir)
        UnLock(dir);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 36);
    if (!IntuitionBase || !write_lib("T:" LIBNAME) || !write_lib(SUBDIR "/" LIBNAME))
        return 20;
    before = windows();
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        expunge();
        g_name = names[i];
        done = 0;
        P_SECTION(g_name);
        CreateNewProcTags(NP_Entry, (ULONG)opener, NP_Name, (ULONG)"opener", TAG_DONE);
        for (j = 0; j < 50 && !done; j++)
            Delay(2);
        P_BOOL("a requester", windows() > before);
        P_BOOL("the opener is back", done);
        if (!done)
            return 5;
        P_BOOL("opened", opened);
        if (g_name[0] == 'T') {
            P_BOOL("Lock", locked);
            P_LONG("IoErr", lockErr);
            P_BOOL("Open", read_);
            P_LONG("IoErr", readErr);
        }
    }
    expunge();
    DeleteFile((STRPTR)"T:" LIBNAME);
    DeleteFile((STRPTR)SUBDIR "/" LIBNAME);
    DeleteFile((STRPTR)SUBDIR);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
