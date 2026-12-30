/*
 * Probe (Task S21): tags of System() and CreateNewProc() with the value 0: does it
 * mean "none", "the creator's" or the same as no tag?  The creator has something for
 * each of them.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define SELF    "SYS:Tests/Probes/dos/tagzero"

struct entry { BPTR next, lock; };

#define STACK   20000   /* of the creator's commands */

/* what the creator has, for the command that System() runs */
struct creator
{
    struct MsgPort port;
    BPTR in, out, file;
    struct MsgPort *console;
};

static struct creator *g_creator;
static volatile LONG g_exits, g_data;

static LONG count(BPTR path)
{
    struct entry *e;
    LONG n = 0;

    for (e = BADDR(path); e && n < 100; e = BADDR(e->next))
        n++;
    return n;
}

static void stream(const char *what, BPTR fh, BPTR creators)
{
    probe_s(what);
    if (!fh || fh == creators)
        probe_s(fh ? " = the creator's\n" : " = none\n");
    else
        P_LONG(" = another, interactive", IsInteractive(fh) != 0);
}

static void whose(const char *what, ULONG value, ULONG creators)
{
    probe_s(what);
    probe_s(!value ? " = none\n" : value == creators ? " = the creator's\n" : " = another\n");
}

static void show(struct creator *c)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    static char buf[200];
    BPTR lock, out;

    out = me->pr_COS;
    me->pr_COS = c->file;
    stream("  input", me->pr_CIS, c->in);
    stream("  output", out, c->out);
    stream("  error", me->pr_CES, 0);
    whose("  console", (ULONG)me->pr_ConsoleTask, (ULONG)c->console);
    P_LONG("  window", (LONG)me->pr_WindowPtr);
    P_LONG("  priority", me->pr_Task.tc_Node.ln_Pri);
    P_LONG("  current directory", me->pr_CurrentDir != 0);
    P_LONG("  home directory", me->pr_HomeDir != 0);
    lock = Lock((STRPTR)"", SHARED_LOCK);
    if (NameFromLock(lock, (STRPTR)buf, sizeof(buf)))
        P_STR("  \"\" is", buf);
    UnLock(lock);
    if (Cli())
    {
        GetCurrentDirName((STRPTR)buf, sizeof(buf));
        P_STR("  its name", buf);
        P_LONG("  path", count(Cli()->cli_CommandDir));
    }
    P_LONG("  variable", GetVar((STRPTR)"tagzero", (STRPTR)buf, sizeof(buf), GVF_LOCAL_ONLY));
}

static int command(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BPTR out = me->pr_COS;

    show((struct creator *)FindPort((STRPTR)"tagzero"));
    P_LONG("  default stack", Cli()->cli_DefaultStack * 4);
    me->pr_COS = out;
    return 0;
}

static void child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BPTR out = me->pr_COS;

    show(g_creator);
    me->pr_COS = out;
    Signal(g_creator->port.mp_SigTask, SIGBREAKF_CTRL_E);
}

static LONG at_exit(register LONG code __asm("d0"), register LONG data __asm("d1"))
{
    g_exits++;
    g_data = data;
    SetIoErr(999);
    return code;
}

static void sys(const char *what, const char *line, ULONG tag, ULONG tag2, ULONG data2)
{
    LONG rc;

    P_SECTION(what);
    SetIoErr(0);
    rc = SystemTags((STRPTR)line, tag2, data2, tag, 0, TAG_DONE);
    P_LONG("  IoErr", IoErr());
    P_LONG("  result", rc);
}

static void proc(const char *what, ULONG tag, BOOL cli)
{
    P_SECTION(what);
    if (!CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"child", NP_Cli, cli, tag, 0, TAG_DONE))
    {
        probe_s("  no process\n");
        return;
    }
    Wait(SIGBREAKF_CTRL_E);
    Delay(3);
}

static void all_procs(BOOL cli)
{
    proc("no tag", TAG_IGNORE, cli);
    proc("NP_CurrentDir", NP_CurrentDir, cli);
    proc("NP_HomeDir", NP_HomeDir, cli);
    proc("NP_Input", NP_Input, cli);
    proc("NP_Output", NP_Output, cli);
    proc("NP_WindowPtr", NP_WindowPtr, cli);
    proc("NP_ConsoleTask", NP_ConsoleTask, cli);
    proc("NP_Priority", NP_Priority, cli);
    proc("NP_CopyVars", NP_CopyVars, cli);
    if (cli)
        proc("NP_Path", NP_Path, cli);
}

int main(int argc, char **argv)
{
    static struct creator c;
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();
    struct MsgPort *console = me->pr_ConsoleTask;
    APTR window = me->pr_WindowPtr;
    struct entry *path;
    char dir[200];
    BPTR old_path, old, cli_ptr, in;
    LONG stack = cli->cli_DefaultStack;

    if (argc > 1)
        return command();

    GetCurrentDirName((STRPTR)dir, sizeof(dir));
    old = CurrentDir(Lock((STRPTR)"S:", SHARED_LOCK));
    SetCurrentDirName((STRPTR)"System:S");
    old_path = cli->cli_CommandDir;
    path = AllocVec(sizeof(*path), MEMF_PUBLIC | MEMF_CLEAR);
    path->lock = Lock((STRPTR)"C:", SHARED_LOCK);
    cli->cli_CommandDir = MKBADDR(path);
    cli->cli_DefaultStack = STACK / 4;
    SetVar((STRPTR)"tagzero", (STRPTR)"word", 4, GVF_LOCAL_ONLY);
    me->pr_ConsoleTask = &me->pr_MsgPort;
    me->pr_WindowPtr = (APTR)-1;
    c.port.mp_Node.ln_Type = NT_MSGPORT;
    c.port.mp_Node.ln_Name = "tagzero";
    c.port.mp_SigTask = me;
    c.port.mp_Flags = PA_IGNORE;
    in = me->pr_CIS;
    c.in = me->pr_CIS = Open((STRPTR)"NIL:", MODE_OLDFILE);  /* the harness's differs */
    c.out = c.file = me->pr_COS;
    c.console = me->pr_ConsoleTask;
    g_creator = &c;
    AddPort(&c.port);

    P_SECTION("System()");
    sys("no tag", SELF " x", TAG_IGNORE, TAG_IGNORE, 0);
    sys("NP_CurrentDir", SELF " x", NP_CurrentDir, TAG_IGNORE, 0);
    sys("NP_WindowPtr", SELF " x", NP_WindowPtr, TAG_IGNORE, 0);
    sys("NP_ConsoleTask", SELF " x", NP_ConsoleTask, TAG_IGNORE, 0);
    sys("NP_Priority", SELF " x", NP_Priority, TAG_IGNORE, 0);
    sys("NP_StackSize", SELF " x", NP_StackSize, TAG_IGNORE, 0);
    sys("NP_CopyVars", SELF " x", NP_CopyVars, TAG_IGNORE, 0);
    sys("NP_Path", SELF " x", NP_Path, TAG_IGNORE, 0);
    sys("SYS_Input", SELF " x", SYS_Input, TAG_IGNORE, 0);
    sys("SYS_Output", SELF " x", SYS_Output, TAG_IGNORE, 0);
    sys("SYS_Error", SELF " x", SYS_Error, TAG_IGNORE, 0);
    sys("NP_ExitCode", "Echo >NIL: a", NP_ExitCode, NP_ExitData, 77);
    P_LONG("  calls", g_exits);
    sys("NP_ExitData", "Echo >NIL: a", NP_ExitData, NP_ExitCode, (ULONG)at_exit);
    P_LONG("  calls", g_exits);
    P_LONG("  data", g_data);
    /* the exit function's SetIoErr(999) is not seen */
    sys("NP_ExitCode, unknown command", "nosuchcommand", TAG_IGNORE, NP_ExitCode, (ULONG)at_exit);
    P_LONG("  calls", g_exits);

    P_SECTION("CreateNewProc()");
    all_procs(FALSE);
    P_SECTION("CreateNewProc(), NP_Cli");
    all_procs(TRUE);
    me->pr_WindowPtr = NULL;
    proc("the creator's window 0", TAG_IGNORE, FALSE);

    P_SECTION("another name for the creator's directory");
    SetCurrentDirName((STRPTR)"elsewhere");
    proc("no tag", TAG_IGNORE, TRUE);
    proc("NP_CurrentDir", NP_CurrentDir, TRUE);
    sys("System()", SELF " x", TAG_IGNORE, TAG_IGNORE, 0);
    P_SECTION("a creator without a CLI");
    cli_ptr = me->pr_CLI;
    me->pr_CLI = 0;
    proc("no tag", TAG_IGNORE, TRUE);
    proc("NP_CurrentDir", NP_CurrentDir, TRUE);
    sys("System()", SELF " x", TAG_IGNORE, TAG_IGNORE, 0);
    me->pr_CLI = cli_ptr;

    RemPort(&c.port);
    Close(me->pr_CIS);
    me->pr_CIS = in;
    me->pr_ConsoleTask = console;
    me->pr_WindowPtr = window;
    UnLock(path->lock);
    FreeVec(path);
    cli->cli_CommandDir = old_path;
    cli->cli_DefaultStack = stack;
    UnLock(CurrentDir(old));
    SetCurrentDirName((STRPTR)dir);
    return 0;
}
