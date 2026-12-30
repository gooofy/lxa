/*
 * Probe (Task S21): the name of a process is a copy: the creator may build it on its
 * stack and use the memory for something else while the process runs.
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

static char g_seen[256];
static struct Task *g_main;

static void copy(char *to, const char *from)
{
    while ((*to++ = *from++))
        ;
}

static void child(void)
{
    Wait(SIGBREAKF_CTRL_F);
    copy(g_seen, FindTask(NULL)->tc_Node.ln_Name);
    Signal(g_main, SIGBREAKF_CTRL_E);
}

static void look(const char *what, struct Task *t, char *name)
{
    P_SECTION(what);
    if (!t)
    {
        probe_s("no process\n");
        return;
    }
    P_LONG("the creator's string", t->tc_Node.ln_Name == name);
    copy(name, "changed");
    P_STR("name", t->tc_Node.ln_Name);
    P_LONG("found by it", FindTask((STRPTR)"probe child") == t);
    Signal(t, SIGBREAKF_CTRL_F);
    Wait(SIGBREAKF_CTRL_E);
    P_STR("in the process", g_seen);
    Delay(5);
    P_LONG("gone", FindTask((STRPTR)"probe child") == NULL);
}

static void quick(void)
{
}

int main(void)
{
    static struct { ULONG size; BPTR next; UWORD jmp; APTR entry; } seg = {16, 0, 0x4ef9, child};
    struct MsgPort *port;
    ULONG before;
    char name[204];
    int i;

    g_main = FindTask(NULL);
    copy(name, "probe child");
    look("CreateNewProc()", (struct Task *)CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)name, TAG_DONE), name);
    copy(name, "probe child");
    look("with a CLI", (struct Task *)CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)name,
                                                        NP_Cli, TRUE, TAG_DONE), name);
    CacheClearU();
    copy(name, "probe child");
    port = CreateProc((STRPTR)name, 0, MKBADDR(&seg.next), 4096);
    look("CreateProc()", port ? port->mp_SigTask : NULL, name);

    P_SECTION("memory");
    for (i = 0; i < 200; i++)
        name[i] = 'x';
    name[200] = 0;
    before = 0;
    for (i = 0; i < 22; i++)
    {
        CreateNewProcTags(NP_Entry, (ULONG)quick, NP_Name, (ULONG)name, TAG_DONE);
        Delay(3);
        if (i == 1)
            before = AvailMem(MEMF_ANY);
    }
    P_LONG("lost with 20 names", (LONG)(before - AvailMem(MEMF_ANY)) > 1000);
    return 0;
}
