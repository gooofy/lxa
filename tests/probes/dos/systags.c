/*
 * Probe (Task S21): the tags of CreateNewProc() in System(): what the shell's process
 * gets of them, seen by a command that it runs, and what becomes of their values.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define SELF    "SYS:Tests/Probes/dos/systags"
#define OUTFILE "T:systags.out"
#define OTHER   "T:systags.run"

struct entry { BPTR next, lock; };

static struct Task *g_main;
static LONG g_exits, g_code, g_data;

static LONG count(BPTR path)
{
    struct entry *e;
    LONG n = 0;

    for (e = BADDR(path); e && n < 100; e = BADDR(e->next))
        n++;
    return n;
}

static BPTR entry(const char *dir)
{
    struct entry *e = AllocVec(sizeof(*e), MEMF_PUBLIC | MEMF_CLEAR);
    e->lock = Lock((STRPTR)dir, SHARED_LOCK);
    return MKBADDR(e);
}

static BOOL is_free(BPTR e)
{
    APTR p = AllocAbs(8, (UBYTE *)BADDR(e));

    if (p)
        FreeMem(p, 8);
    return p != NULL;
}

/* the command: its process is the shell's */
static int command(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();
    static char buf[200];

    P_STR("  name", me->pr_Task.tc_Node.ln_Name);
    P_LONG("  priority", me->pr_Task.tc_Node.ln_Pri);
    P_LONG("  default stack", cli->cli_DefaultStack * 4);
    P_LONG("  path", count(cli->cli_CommandDir));
    NameFromLock(me->pr_CurrentDir, (STRPTR)buf, sizeof(buf));
    P_STR("  current directory", buf);
    GetCurrentDirName((STRPTR)buf, sizeof(buf));
    P_STR("  its name in the CLI", buf);
    P_LONG("  window", (LONG)me->pr_WindowPtr);
    P_LONG("  console", me->pr_ConsoleTask != NULL);
    P_LONG("  variable", GetVar((STRPTR)"systags", (STRPTR)buf, sizeof(buf), GVF_LOCAL_ONLY));
    return 3;
}

static LONG at_exit(register LONG code __asm("d0"), register LONG data __asm("d1"))
{
    g_exits++;
    g_code = code;
    g_data = data;
    return code;
}

static void show_file(const char *name)
{
    static char buf[1200];
    BPTR fh = Open((STRPTR)name, MODE_OLDFILE);
    LONG n = fh ? Read(fh, buf, sizeof(buf) - 1) : 0;

    if (fh)
        Close(fh);
    buf[n > 0 ? n : 0] = 0;
    probe_s(buf);
    DeleteFile((STRPTR)name);
}

static void run(const char *line, struct TagItem *tags, BOOL asynch)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc;

    rc = SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, SYS_Asynch, asynch, TAG_MORE, (ULONG)tags);
    if (!asynch || rc == -1)
    {
        Close(in);
        Close(out);
    }
    Delay(asynch ? 50 : 5);
    P_LONG("result", rc);
    show_file(OUTFILE);
}

static void one(const char *what, ULONG tag, ULONG data)
{
    struct TagItem tags[2];

    tags[0].ti_Tag = tag;
    tags[0].ti_Data = data;
    tags[1].ti_Tag = TAG_DONE;
    P_SECTION(what);
    run(SELF " x", tags, FALSE);
}

/* a process without a CLI calls System() */
static void no_cli(void)
{
    static struct TagItem none[] = {{TAG_DONE}};

    run(SELF " x", none, FALSE);
    Signal(g_main, SIGBREAKF_CTRL_E);
}

/* so little memory that no process can be made */
static void no_memory(BPTR path)
{
    static struct { void *next; } *hog, *p;
    ULONG size;
    LONG rc, err;

    Forbid();
    for (size = 0x1000000; size >= 1024; size >>= 1)
        while ((p = AllocMem(size, MEMF_ANY)))
        {
            p->next = hog;
            hog = p;
            ((ULONG *)p)[1] = size;
        }
    rc = SystemTags((STRPTR)"Path", NP_Path, path, TAG_DONE);
    err = IoErr();
    while ((p = hog))
    {
        hog = p->next;
        FreeMem(p, ((ULONG *)p)[1]);
    }
    Permit();
    P_LONG("result", rc);
    P_LONG("IoErr", err);
    P_LONG("free", is_free(path));
}

int main(int argc, char **argv)
{
    struct TagItem exits[] = {{NP_ExitCode, (ULONG)at_exit}, {NP_ExitData, 77}, {TAG_DONE}};
    struct TagItem path[] = {{NP_Path, 0}, {TAG_DONE}, {TAG_DONE}};
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();
    APTR window = me->pr_WindowPtr;
    struct TagItem tags[1];
    BPTR old, lock, lock2;
    LONG stack;

    if (argc > 1)
        return command();

    g_main = &me->pr_Task;
    old = cli->cli_CommandDir;
    cli->cli_CommandDir = entry("C:");
    ((struct entry *)BADDR(cli->cli_CommandDir))->next = entry("S:");
    SetVar((STRPTR)"systags", (STRPTR)"word", 4, GVF_LOCAL_ONLY);
    lock = Lock((STRPTR)"RAM:", SHARED_LOCK);
    lock = CurrentDir(lock);

    one("no tag", TAG_IGNORE, 0);
    one("NP_Name", NP_Name, (ULONG)"other name");
    one("NP_Priority", NP_Priority, 2);
    one("NP_StackSize", NP_StackSize, 50000);
    one("NP_StackSize, small", NP_StackSize, 8192);
    one("NP_CurrentDir", NP_CurrentDir, Lock((STRPTR)"L:", SHARED_LOCK));
    stack = cli->cli_DefaultStack;
    cli->cli_DefaultStack = 12000 / 4;
    one("the caller's default stack 12000", TAG_IGNORE, 0);
    P_SECTION("Run with that");
    tags[0].ti_Tag = TAG_DONE;
    run("Run >NIL: " SELF " x >" OTHER, tags, FALSE);
    Delay(100);
    show_file(OTHER);
    cli->cli_DefaultStack = stack;
    P_SECTION("a caller without a CLI");
    CreateNewProcTags(NP_Entry, (ULONG)no_cli, NP_Name, (ULONG)"no CLI", NP_StackSize, 16000,
                      NP_Output, Output(), NP_CloseOutput, FALSE, TAG_DONE);
    Wait(SIGBREAKF_CTRL_E);
    Delay(5);
    lock2 = CreateDir((STRPTR)"RAM:systagsdir");
    ChangeMode(CHANGE_LOCK, lock2, SHARED_LOCK);
    P_SECTION("NP_CurrentDir, whose lock is it then");
    path[0].ti_Tag = NP_CurrentDir;
    path[0].ti_Data = lock2;
    run("Echo a", path, FALSE);
    P_LONG("deleted", DeleteFile((STRPTR)"RAM:systagsdir"));
    path[0].ti_Tag = NP_Path;
    one("SYS_UserShell", SYS_UserShell, TRUE);
    one("NP_CopyVars", NP_CopyVars, FALSE);
    one("NP_ConsoleTask", NP_ConsoleTask, (ULONG)&me->pr_MsgPort);
    one("NP_WindowPtr -1", NP_WindowPtr, -1);
    me->pr_WindowPtr = (APTR)-1;
    one("the caller's window -1", TAG_IGNORE, 0);
    one("and NP_WindowPtr 0", NP_WindowPtr, 0);
    me->pr_WindowPtr = window;

    P_SECTION("NP_ExitCode");
    run(SELF " x", exits, FALSE);
    P_LONG("calls", g_exits);
    P_LONG("code", g_code);
    P_LONG("data", g_data);
    P_SECTION("NP_ExitCode, a command that fails");
    run("nosuchcommand", exits, FALSE);
    P_LONG("calls", g_exits);
    P_LONG("code", g_code);
    P_SECTION("NP_ExitCode, SYS_Asynch");
    g_exits = 0;
    run(SELF " x", exits, TRUE);
    Delay(150);
    P_LONG("calls", g_exits);
    P_LONG("code", g_code);
    P_LONG("data", g_data);

    P_SECTION("NP_Path");
    path[0].ti_Data = entry("L:");
    run("Path", path, FALSE);
    P_LONG("free", is_free(path[0].ti_Data));
    path[0].ti_Data = entry("L:");
    run("Path", path, TRUE);
    P_LONG("free", is_free(path[0].ti_Data));
    path[0].ti_Data = entry("L:");
    run("nosuchcommand", path, FALSE);
    P_LONG("free", is_free(path[0].ti_Data));
    P_SECTION("NP_Path 0");
    path[0].ti_Data = 0;
    run("Path", path, FALSE);
    P_SECTION("NP_Path, no memory for the process");
    no_memory(entry("L:"));
    P_SECTION("NP_Path, no memory for the command's stack");
    path[0].ti_Data = entry("L:");
    path[1].ti_Tag = NP_StackSize;
    path[1].ti_Data = 0x20000000;
    run(SELF " x", path, FALSE);
    P_LONG("free", is_free(path[0].ti_Data));
    P_LONG("the caller's path", count(cli->cli_CommandDir));

    UnLock(CurrentDir(lock));
    cli->cli_CommandDir = old;
    return 0;
}
