/*
 * Probe (Task F1): the command name of a process that CreateNewProc() makes with
 * NP_Cli: that of NP_CommandName or the creator's.  Programs count on it: SAS/C's
 * startup code puts it in front of the arguments, and with an empty name it
 * overwrites 64 KB of memory (the operators of Art Department Professional).
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static struct Process *g_me = NULL;
static BOOL g_has = FALSE, g_change = FALSE;
static LONG g_ok = 0, g_len = 0, g_err = 0;
static char g_name[256], g_got[256], g_args[64];

/* the name as it is in the CLI: a BSTR */
static LONG read_name(struct CommandLineInterface *cli, char *to)
{
    UBYTE *b = (UBYTE *)BADDR(cli->cli_CommandName);
    LONG i, n = b ? b[0] : -1;

    for (i = 0; i < n; i++)
        to[i] = b[1 + i];
    to[i > 0 ? i : 0] = 0;
    return n;
}

static LONG length(const char *s)
{
    LONG n = 0;

    while (s[n])
        n++;
    return n;
}

static void child(void)
{
    struct Process *pr = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
    LONG i;

    for (i = 0; pr->pr_Arguments && pr->pr_Arguments[i] && i < 63; i++)
        g_args[i] = pr->pr_Arguments[i];
    g_args[i] = 0;
    g_has = cli != NULL;
    g_len = cli ? read_name(cli, g_name) : 0;
    g_got[0] = 0;
    SetIoErr(0);
    g_ok = GetProgramName((STRPTR)g_got, sizeof(g_got));
    g_err = IoErr();
    if (g_change)
        SetProgramName((STRPTR)"the child's");
    Forbid();
    Signal((struct Task *)g_me, SIGBREAKF_CTRL_E);
}

static void start(const char *what, LONG cli, ULONG tag, ULONG data, const char *args)
{
    P_SECTION(what);
    if (!CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"its process", NP_Cli, cli,
                           args ? NP_Arguments : TAG_IGNORE, (ULONG)args, tag, data, TAG_DONE))
    {
        probe_s("no process\n");
        return;
    }
    Wait(SIGBREAKF_CTRL_E);
    Delay(5);
    P_BOOL("a CLI", g_has);
    if (g_has)
    {
        P_LONG("length", g_len);
        P_STR("name", g_name);
    }
    P_BOOL("GetProgramName()", g_ok);
    P_STR("it gives", g_got);
    P_LONG("IoErr", g_err);
    if (args)
        P_STR("arguments", g_args);
}

int main(void)
{
    struct CommandLineInterface *cli = Cli();
    BPTR my_cli;
    char own[256], given[101], now[256];
    LONG i;

    g_me = (struct Process *)FindTask(NULL);
    if (!cli)
    {
        probe_s("no CLI\n");
        return 20;
    }
    my_cli = g_me->pr_CLI;
    read_name(cli, own);
    for (i = 0; i < 100; i++)
        given[i] = 'a' + i % 26;
    given[100] = 0;

    SetProgramName((STRPTR)"Drawer/creator");
    start("no tag", TRUE, TAG_IGNORE, 0, NULL);
    start("no tag, with arguments", TRUE, TAG_IGNORE, 0, "one two\n");
    start("NP_CommandName", TRUE, NP_CommandName, (ULONG)"given", NULL);
    start("NP_CommandName, with arguments", TRUE, NP_CommandName, (ULONG)"given", "one two\n");
    start("NP_CommandName \"\"", TRUE, NP_CommandName, (ULONG)"", NULL);
    start("NP_CommandName 0", TRUE, NP_CommandName, 0, NULL);
    start("NP_CommandName of 100 characters", TRUE, NP_CommandName, (ULONG)given, NULL);
    start("NP_CommandName without NP_Cli", FALSE, NP_CommandName, (ULONG)"given", NULL);
    g_change = TRUE;
    start("the child changes it", TRUE, TAG_IGNORE, 0, NULL);
    g_change = FALSE;
    read_name(cli, now);
    P_STR("the creator's", now);

    SetProgramName((STRPTR)given);
    read_name(cli, now);
    P_LONG("the creator's length", length(now));
    start("a creator's of 100 characters", TRUE, TAG_IGNORE, 0, NULL);
    SetProgramName((STRPTR)"");
    start("a creator's that is empty", TRUE, TAG_IGNORE, 0, NULL);
    SetProgramName((STRPTR)own);

    g_me->pr_CLI = 0;
    start("a creator without a CLI", TRUE, TAG_IGNORE, 0, NULL);
    start("a creator without a CLI, NP_CommandName", TRUE, NP_CommandName, (ULONG)"given", NULL);
    g_me->pr_CLI = my_cli;
    return 0;
}
