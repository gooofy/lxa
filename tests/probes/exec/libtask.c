/*
 * Probe (Phase 281): who runs the vectors of a disk library, and what they
 * see.  On AmigaOS 3.1 the process "ramlib" (priority 0 whatever the opener
 * has) loads the file and runs Init, with the opener's current directory,
 * home directory and pr_WindowPtr; the opener runs Open and Close; Expunge
 * runs in whoever expunges.  So a relative name and PROGDIR: resolve as for
 * the opener, a plain task has no directories, and the opener's IoErr()
 * does not change.  OpenLibrary() under Forbid() works and leaves the
 * nesting as it was.
 *
 * The same for a device and OpenDevice() (Task S19).
 *
 * Not printed: ramlib's stack size (2048 bytes on 3.1; lxa's has more, its
 * ROM functions need it).
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"
#include "subtask.h"
#include "liblife/log.h"
#include "liblife/lxaprobe_library.h"
#include "liblife/lxaprobe_device.h"

#define LIBNAME "lxaprobe.library"
#define DEVNAME "lxaprobe.device"
#define SUBDIR  "T:lxaprobe_dir"

struct Seen {
    char what;
    char name[16];                  /* the task's, for Init only */
    UBYTE type;
    BOOL byOpener, byMain, sameDir;
    BYTE pri, nest;
    LONG windowPtr, ioErr;
};

static struct Log g_log;
static struct Seen g_seen[8];
static int g_n;
static struct Task *g_main, *g_opener;
static APTR volatile g_lib;
static const char *g_name, *g_home;
static BPTR g_dir;
static LONG g_err;
static BOOL g_device;               /* g_name is a device's */
static struct IOStdReq g_io;

/* the library, or for a device the request */
static APTR open_it(void)
{
    if (!g_device)
        return OpenLibrary((STRPTR)g_name, 0);
    return OpenDevice((STRPTR)g_name, 0, (struct IORequest *)&g_io, 0) ? NULL : &g_io;
}

static void close_it(APTR p)
{
    if (!g_device)
        CloseLibrary((struct Library *)p);
    else if (p)
        CloseDevice((struct IORequest *)p);
}

static void hook(struct Log *log, char what)
{
    struct Task *t = SysBase->ThisTask;
    struct Seen *s = &g_seen[g_n];
    int i;

    if (g_n == 8)
        return;
    g_n++;
    s->what = what;
    s->nest = SysBase->TDNestCnt;
    s->type = t->tc_Node.ln_Type;
    s->pri = t->tc_Node.ln_Pri;
    s->byOpener = t == g_opener;
    s->byMain = t == g_main;
    for (i = 0; i < 15 && t->tc_Node.ln_Name[i]; i++)
        s->name[i] = t->tc_Node.ln_Name[i];
    s->name[i] = 0;
    if (s->type == NT_PROCESS) {
        struct Process *p = (struct Process *)t;

        s->sameDir = p->pr_CurrentDir == g_dir;
        s->windowPtr = (LONG)p->pr_WindowPtr;
        s->ioErr = p->pr_Result2;
    }
}

static void show(void)
{
    int i;

    for (i = 0; i < g_n; i++) {
        struct Seen *s = &g_seen[i];

        probe_s("  ");
        probe_ch(s->what);
        probe_s(s->byOpener ? " by the opener" : s->byMain ? " by main" : " by ");
        if (!s->byOpener && !s->byMain)
            probe_s(s->name);
        probe_s(", TDNestCnt ");
        probe_dec(s->nest);
        if (s->what == 'I') {
            probe_s(", type ");
            probe_dec(s->type);
            probe_s(", pri ");
            probe_dec(s->pri);
            probe_s(s->sameDir ? ", opener's directory" : ", another directory");
            probe_s(", pr_WindowPtr ");
            probe_dec(s->windowPtr);
            probe_s(", IoErr ");
            probe_dec(s->ioErr);
        }
        probe_ch('\n');
    }
    g_n = 0;
}

static void failing_alloc(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

static void opener(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BOOL isProcess = me->pr_Task.tc_Node.ln_Type == NT_PROCESS;
    BPTR home = 0, old = 0;

    g_opener = &me->pr_Task;
    g_dir = isProcess ? me->pr_CurrentDir : 0;
    if (g_home) {
        home = Lock((STRPTR)g_home, SHARED_LOCK);
        old = SetProgramDir(home);
    }
    if (isProcess)
        SetIoErr(1234);
    g_lib = open_it();
    if (isProcess)
        g_err = IoErr();
    if (g_lib)
        close_it(g_lib);
    if (g_home) {
        SetProgramDir(old);
        UnLock(home);
    }
    Forbid();                       /* until the task is gone */
    Signal(g_main, SIGBREAKF_CTRL_F);
}

static void result(void)
{
    P_NULL(g_device ? "OpenDevice" : "OpenLibrary", g_lib);
    show();
    failing_alloc();
    show();
}

static void run(const char *title, const char *name, LONG pri, LONG win, const char *dir, const char *home)
{
    P_SECTION(title);
    g_name = name;
    g_home = home;
    g_lib = NULL;
    if (!CreateNewProcTags(NP_Entry, (ULONG)opener, NP_Name, (ULONG)"opener", NP_Priority, pri,
                           NP_WindowPtr, win, NP_CurrentDir, Lock((STRPTR)dir, SHARED_LOCK), TAG_DONE))
        return;
    Wait(SIGBREAKF_CTRL_F);
    P_LONG("IoErr", g_err);
    result();
}

static void run_task(const char *title, const char *name)
{
    struct Task *t;

    P_SECTION(title);
    g_name = name;
    g_home = NULL;
    g_lib = NULL;
    t = start_task("opener", opener, 0);
    Wait(SIGBREAKF_CTRL_F);
    free_task(t);
    result();
}

static void run_forbidden(const char *name)
{
    APTR p;
    BYTE nest;

    P_SECTION("under Forbid()");
    g_name = name;
    g_opener = g_main;
    g_dir = ((struct Process *)g_main)->pr_CurrentDir;
    Forbid();
    p = open_it();
    nest = SysBase->TDNestCnt;
    Permit();
    P_NULL(g_device ? "OpenDevice" : "OpenLibrary", p);
    P_LONG("TDNestCnt after it", nest);
    show();
    if (p)
        close_it(p);
    failing_alloc();
    show();
}

static BOOL write_file(const char *path, const void *data, LONG len)
{
    BPTR fh = Open((STRPTR)path, MODE_NEWFILE);

    if (!fh)
        return FALSE;
    Write(fh, (APTR)data, len);
    Close(fh);
    return TRUE;
}

int main(void)
{
    BPTR dir = CreateDir((STRPTR)SUBDIR);

    if (dir)
        UnLock(dir);
    if (!write_file("T:" LIBNAME, lxaprobe_library, sizeof(lxaprobe_library)) ||
        !write_file(SUBDIR "/" LIBNAME, lxaprobe_library, sizeof(lxaprobe_library)) ||
        !write_file("T:" DEVNAME, lxaprobe_device, sizeof(lxaprobe_device)) ||
        !write_file(SUBDIR "/" DEVNAME, lxaprobe_device, sizeof(lxaprobe_device)))
        return 20;
    g_main = FindTask(NULL);
    g_log.port.mp_Node.ln_Name = (char *)LOG_NAME;
    g_log.port.mp_Flags = PA_IGNORE;
    g_log.hook = hook;
    AddPort(&g_log.port);

    run("a process", "T:" LIBNAME, 0, 0, "T:", NULL);
    run("priority 5, pr_WindowPtr -1", "T:" LIBNAME, 5, -1, "T:", NULL);
    run("priority -5", "T:" LIBNAME, -5, 0, "SYS:", NULL);
    run("relative name", LIBNAME, 0, 0, SUBDIR, NULL);
    run("relative name with a drawer", "lxaprobe_dir/" LIBNAME, 0, 0, "T:", NULL);
    run("relative name, wrong directory", LIBNAME, 0, 0, "SYS:", NULL);
    run("PROGDIR:", "PROGDIR:" LIBNAME, 0, 0, "SYS:", SUBDIR);
    run("PROGDIR:, not there", "PROGDIR:" LIBNAME, 0, 0, SUBDIR, "SYS:");
    run("no such volume, pr_WindowPtr -1", "lxanovol:" LIBNAME, 0, -1, "T:", NULL);
    run_task("a task", "T:" LIBNAME);
    run_task("a task, relative name", LIBNAME);

    run_forbidden("T:" LIBNAME);

    g_device = TRUE;
    run("device: a process", "T:" DEVNAME, 0, 0, "T:", NULL);
    run("priority 5, pr_WindowPtr -1", "T:" DEVNAME, 5, -1, "T:", NULL);
    run("relative name", DEVNAME, 0, 0, SUBDIR, NULL);
    run("relative name, wrong directory", DEVNAME, 0, 0, "SYS:", NULL);
    run("PROGDIR:", "PROGDIR:" DEVNAME, 0, 0, "SYS:", SUBDIR);
    run("no such volume, pr_WindowPtr -1", "lxanovol:" DEVNAME, 0, -1, "T:", NULL);
    run_task("a task", "T:" DEVNAME);
    run_task("a task, relative name", DEVNAME);
    run_forbidden("T:" DEVNAME);

    RemPort(&g_log.port);
    DeleteFile((STRPTR)"T:" LIBNAME);
    DeleteFile((STRPTR)SUBDIR "/" LIBNAME);
    DeleteFile((STRPTR)"T:" DEVNAME);
    DeleteFile((STRPTR)SUBDIR "/" DEVNAME);
    DeleteFile((STRPTR)SUBDIR);
    return 0;
}
