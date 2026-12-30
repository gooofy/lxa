/*
 * Probe (Task S12j): the memory of commands and processes with a CLI is free again
 * when they have ended, whoever starts them: CreateNewProc(), System(), Execute().
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

#define TIMES  10
#define ROOM   40       /* less than a call may lose: other tasks need memory, too */

BOOL g_exit = FALSE, g_own = FALSE, g_vars = FALSE;

static void child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);

    if (g_own)
    {
        me->pr_CLI = MKBADDR(AllocDosObject(DOS_CLI, NULL));
        me->pr_Flags |= PRF_FREECLI;
    }
    if (g_vars)
    {
        SetVar("probe", "a value that is longer than the name", -1, GVF_LOCAL_ONLY);
        SetVar("probealias", "Echo", -1, GVF_LOCAL_ONLY | LV_ALIAS);
        SetVar("empty", "", 0, GVF_LOCAL_ONLY);
    }
    if (g_exit)
        Exit(3);
}

static void process(BOOL cli)
{
    CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"probe child", NP_Cli, cli, TAG_DONE);
    Delay(3);
}

static void with_cli(void)  { process(TRUE); }
static void with_exit(void) { g_exit = TRUE; process(TRUE); g_exit = FALSE; }
static void own_cli(void)   { g_own = TRUE; process(FALSE); g_own = FALSE; }
static void variables(void) { g_vars = TRUE; process(FALSE); g_vars = FALSE; }

static void system_waits(void)
{
    BPTR in = Open("NIL:", MODE_OLDFILE), out = Open("NIL:", MODE_NEWFILE);

    SystemTags("Echo x", SYS_Input, in, SYS_Output, out, TAG_DONE);
    Close(in);
    Close(out);
}

static void system_asynch(void)
{
    SystemTags("Echo x", SYS_Input, Open("NIL:", MODE_OLDFILE), SYS_Output, Open("NIL:", MODE_NEWFILE),
               SYS_Asynch, TRUE, TAG_DONE);
    Delay(15);
}

static void execute_line(void)
{
    BPTR out = Open("NIL:", MODE_NEWFILE);

    Execute("Echo x", 0, out);
    Close(out);
}

static void execute_run(void)
{
    BPTR in = Open("NIL:", MODE_OLDFILE);

    Execute("Run >NIL: Echo >NIL: x", in, in);
    Close(in);
    Delay(20);
}

static ULONG memory(void)
{
    Delay(10);
    return AvailMem(MEMF_ANY);
}

static void look(const char *what, void (*f)(void))
{
    ULONG before;
    LONG lost;
    int i;

    f();
    f();
    before = memory();
    for (i = 0; i < TIMES; i++)
        f();
    lost = (LONG)(before - memory()) / TIMES;
    probe_s(what);
    if (lost < ROOM)
        probe_s(": all free\n");
    else
    {
        probe_s(": lost ");
        probe_dec(lost);
        probe_s(" bytes a call\n");
    }
    probe_flush();
}

int main(void)
{
    look("process with a CLI", with_cli);
    look("it calls Exit()", with_exit);
    look("process with a CLI of its own", own_cli);
    look("process with variables", variables);
    SetVar("inherited", "by each of the next", -1, GVF_LOCAL_ONLY);
    SetVar("say", "Echo", -1, GVF_LOCAL_ONLY | LV_ALIAS);
    look("process with its creator's", with_cli);
    look("System()", system_waits);
    look("System(), SYS_Asynch", system_asynch);
    look("Execute()", execute_line);
    look("Execute(), Run", execute_run);
    return 0;
}
