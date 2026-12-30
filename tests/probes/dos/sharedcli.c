/*
 * Probe (Task S12j): a program that detaches itself with CreateProc() and gives the
 * new process the CLI and the streams of the shell that started it, so that commands
 * keep their paths (Asm-Pro does).  The CLI stays the shell's when that process
 * ends: only a process with PRF_FREECLI frees its CLI, one that was made with NP_Cli.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

static struct Process *g_me = NULL;
static BOOL g_share = FALSE;
static LONG g_flag = 0;
static BOOL g_has = FALSE;

static void child(void)
{
    struct Process *pr = (struct Process *)FindTask(NULL);

    g_flag = (pr->pr_Flags & PRF_FREECLI) != 0;
    g_has = pr->pr_CLI != 0;
    if (g_share)
    {
        pr->pr_CLI = g_me->pr_CLI;
        pr->pr_CIS = g_me->pr_CIS;
        pr->pr_COS = g_me->pr_COS;
    }
    Forbid();
    Signal((struct Task *)g_me, SIGBREAKF_CTRL_E);
}

static ULONG g_seg[4] __attribute__((aligned(4))) = {0};

static void look(const char *what)
{
    P_SECTION(what);
    P_LONG("has a CLI", g_has);
    P_LONG("PRF_FREECLI", g_flag);
}

int main(void)
{
    struct CommandLineInterface *cli, before;
    UWORD *code = (UWORD *)&g_seg[1];
    APTR mem[8];
    int i;
    BOOL same;

    g_me = (struct Process *)FindTask(NULL);
    cli = Cli();
    if (!cli)
    {
        probe_s("no CLI\n");
        return 20;
    }

    CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"child", TAG_DONE);
    Wait(SIGBREAKF_CTRL_E);
    look("CreateNewProc()");
    CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"child", NP_Cli, TRUE, TAG_DONE);
    Wait(SIGBREAKF_CTRL_E);
    look("CreateNewProc() with NP_Cli");

    code[0] = 0x4ef9;                   /* jmp child */
    *(ULONG *)&code[1] = (ULONG)child;
    CacheClearU();
    before = *cli;
    g_share = TRUE;
    CreateProc((STRPTR)"child", 0, MKBADDR(g_seg), 4096);
    Wait(SIGBREAKF_CTRL_E);
    Delay(5);
    look("CreateProc() with this program's CLI");
    /* whoever gets the memory of a freed CLI overwrites it */
    for (i = 0; i < 8; i++)
    {
        ULONG *p = mem[i] = AllocMem(sizeof(*cli) + (i & 3) * 8, MEMF_PUBLIC);
        ULONG k;

        for (k = 0; p && k < sizeof(*cli) / 4; k++)
            p[k] = 0xdeadbeef;
    }
    same = cli->cli_SetName == before.cli_SetName && cli->cli_CommandDir == before.cli_CommandDir &&
           cli->cli_CommandName == before.cli_CommandName && cli->cli_FailLevel == before.cli_FailLevel &&
           cli->cli_Prompt == before.cli_Prompt && cli->cli_StandardOutput == before.cli_StandardOutput &&
           cli->cli_DefaultStack == before.cli_DefaultStack && cli->cli_Module == before.cli_Module;
    P_LONG("this program's CLI is as before", same);
    for (i = 0; i < 8; i++)
        if (mem[i])
            FreeMem(mem[i], sizeof(*cli) + (i & 3) * 8);
    return 0;
}
