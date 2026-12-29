/*
 * Probe (Task S12f): PROGDIR: is the home directory of the process that uses
 * the name, not that of the program the machine was started with.
 * AmigaWriter starts its picture loader with NP_HomeDir, and that looks for
 * PROGDIR:picture.wizard.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosasl.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static struct Task *parent;
static BPTR out;

static void make(const char *name, const char *text)
{
    BPTR fh = Open((STRPTR)name, MODE_NEWFILE);

    if (fh)
    {
        Write(fh, (APTR)text, 1);
        Close(fh);
    }
}

/* what the file says, or the error */
static void look(const char *name)
{
    char c = '?';
    BPTR fh, l;

    probe_s("  ");
    probe_s(name);
    SetIoErr(0);
    fh = Open((STRPTR)name, MODE_OLDFILE);
    if (fh)
    {
        Read(fh, &c, 1);
        Close(fh);
        probe_s(": reads ");
        probe_ch(c);
    }
    else
        P_LONG(": Open error", IoErr());
    if (fh)
        probe_ch('\n');
    SetIoErr(0);
    l = Lock((STRPTR)name, SHARED_LOCK);
    P_LONG("    Lock error", l ? 0 : IoErr());
    if (l)
        UnLock(l);
}

static void where(void)
{
    static char buf[100];
    BPTR l = Lock((STRPTR)"PROGDIR:", SHARED_LOCK);

    probe_s("  PROGDIR: is ");
    if (l && NameFromLock(l, (STRPTR)buf, sizeof(buf)))
        probe_s(buf);
    else
        probe_s("nowhere");
    probe_ch('\n');
    if (l)
        UnLock(l);
}

static void child(void)
{
    BPTR old = SelectOutput(out);

    where();
    look("PROGDIR:which");
    SelectOutput(old);
    Forbid();
    Signal(parent, SIGBREAKF_CTRL_F);
}

static void start(const char *what, ULONG tag, ULONG value)
{
    struct TagItem tags[] = {{NP_Entry, (ULONG)child}, {NP_WindowPtr, (ULONG)-1}, {tag, value}, {TAG_DONE, 0}};

    probe_s(what);
    probe_ch('\n');
    if (CreateNewProc(tags))
        Wait(SIGBREAKF_CTRL_F);
}

/* a segment list for CreateProc(): size, next, "jmp child" */
static struct { ULONG size, next; UWORD jmp; ULONG to; UWORD pad; } seg __attribute__((aligned(4)));

int main(void)
{
    static struct { struct AnchorPath ap; UBYTE buf[100]; } an __attribute__((aligned(4)));
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    BPTR one, two, home;

    parent = &me->pr_Task;
    out = Output();
    me->pr_WindowPtr = (APTR)-1;
    UnLock(CreateDir((STRPTR)"RAM:progdir1"));
    UnLock(CreateDir((STRPTR)"RAM:progdir1/sub"));
    UnLock(CreateDir((STRPTR)"RAM:progdir2"));
    make("RAM:progdir1/which", "1");
    make("RAM:progdir1/sub/which", "s");
    make("RAM:progdir2/which", "2");
    make("RAM:which", "r");
    one = Lock((STRPTR)"RAM:progdir1", SHARED_LOCK);
    two = Lock((STRPTR)"RAM:progdir2", SHARED_LOCK);

    home = SetProgramDir(one);
    probe_s("home 1\n");
    where();
    look("PROGDIR:which");
    look("progdir:WHICH");
    look("PROGDIR:sub/which");
    look("PROGDIR:sub//which");
    look("PROGDIR:/progdir2/which");
    look("PROGDIR:/which");
    look("PROGDIR:none");
    look("PROGDIR::which");
    look("PROGDIR:RAM:which");

    SetProgramDir(two);
    probe_s("home 2\n");
    where();
    look("PROGDIR:which");
    UnLock(CreateDir((STRPTR)"PROGDIR:new"));
    P_LONG("  Rename", Rename((STRPTR)"PROGDIR:new", (STRPTR)"PROGDIR:newer") != 0);
    P_LONG("  SetComment", SetComment((STRPTR)"PROGDIR:newer", (STRPTR)"x") != 0);
    P_LONG("  SetProtection", SetProtection((STRPTR)"PROGDIR:newer", 0) != 0);
    look("RAM:progdir2/newer");
    P_LONG("  DeleteFile", DeleteFile((STRPTR)"PROGDIR:newer") != 0);
    an.ap.ap_Strlen = 100;
    if (!MatchFirst((STRPTR)"PROGDIR:w#?", &an.ap))
    {
        probe_s("  MatchFirst ");
        probe_s((char *)an.ap.ap_Buf);
        probe_ch('\n');
    }
    MatchEnd(&an.ap);
    P_LONG("  LoadSeg", LoadSeg((STRPTR)"PROGDIR:which") != 0);

    start("child, no tag", TAG_IGNORE, 0);
    start("child, NP_HomeDir 1", NP_HomeDir, (ULONG)DupLock(one));
    start("child, NP_HomeDir 0", NP_HomeDir, 0);
    start("child, NP_CurrentDir 1/sub", NP_CurrentDir, (ULONG)Lock((STRPTR)"RAM:progdir1/sub", SHARED_LOCK));

    probe_s("CreateProc()\n");
    seg.size = sizeof(seg);
    seg.jmp = 0x4ef9;
    seg.to = (ULONG)child;
    CacheClearU();
    if (CreateProc((STRPTR)"child", 0, MKBADDR(&seg.next), 4096))
        Wait(SIGBREAKF_CTRL_F);

    probe_s("no home\n");
    SetProgramDir(0);
    where();
    look("PROGDIR:which");

    SetProgramDir(home);
    UnLock(one);
    UnLock(two);
    DeleteFile((STRPTR)"RAM:progdir1/sub/which");
    Delay(5);
    P_LONG("sub deleted", DeleteFile((STRPTR)"RAM:progdir1/sub") != 0);
    DeleteFile((STRPTR)"RAM:progdir1/which");
    DeleteFile((STRPTR)"RAM:progdir2/which");
    DeleteFile((STRPTR)"RAM:which");
    /* the locks of NP_HomeDir and NP_CurrentDir went with the children */
    P_LONG("deleted", DeleteFile((STRPTR)"RAM:progdir1") != 0);
    P_LONG("deleted", DeleteFile((STRPTR)"RAM:progdir2") != 0);
    me->pr_WindowPtr = win;
    return 0;
}
