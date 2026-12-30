/*
 * Probe (Task S12j): NP_CopyVars.  A new process gets copies of its creator's local
 * variables and aliases, unless the tag says FALSE.  Printed is the child's list:
 * type, lv_Flags, name and value, and whether it is a copy.  Left out: no memory for
 * a copy.  3.1 returns NULL then and loses memory, or hangs; what lxa does is tested
 * by Tests/Dos/CopyVarsMemory.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

struct Seen { UWORD type, flags; ULONG len; BOOL copy; char name[16], value[24]; };
struct Seen g_seen[12] = {{0}};
LONG g_count = 0;
struct Process *g_me = NULL;
struct Process *g_child = NULL;
ULONG g_tag = TAG_IGNORE, g_value = 0;

static struct LocalVar *first(struct Process *p) { return (struct LocalVar *)p->pr_LocalVars.mlh_Head; }

static void child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct LocalVar *v, *of;
    int i;

    g_count = 0;
    for (v = first(me); v->lv_Node.ln_Succ && g_count < 12; v = (struct LocalVar *)v->lv_Node.ln_Succ)
    {
        struct Seen *s = &g_seen[g_count++];

        s->type = v->lv_Node.ln_Type;
        s->flags = v->lv_Flags;
        s->len = v->lv_Len;
        s->copy = TRUE;
        for (of = first(g_me); of->lv_Node.ln_Succ; of = (struct LocalVar *)of->lv_Node.ln_Succ)
            if (of == v || of->lv_Node.ln_Name == v->lv_Node.ln_Name || (v->lv_Value && of->lv_Value == v->lv_Value))
                s->copy = FALSE;
        for (i = 0; i < 15 && v->lv_Node.ln_Name[i]; i++)
            s->name[i] = v->lv_Node.ln_Name[i];
        s->name[i] = 0;
        for (i = 0; i < 24; i++)
            s->value[i] = i < (LONG)v->lv_Len ? v->lv_Value[i] : 0;
    }
    SetVar("number", "changed by the child", -1, GVF_LOCAL_ONLY);
    DeleteVar("text", GVF_LOCAL_ONLY);
    Forbid();
    Signal((struct Task *)g_me, SIGBREAKF_CTRL_E);
}

static void show(void)
{
    int i, k;

    for (i = 0; i < g_count; i++)
    {
        struct Seen *s = &g_seen[i];

        probe_hex(s->type, 2);
        probe_s(" flags "); probe_hex(s->flags, 4);
        probe_s(s->copy ? " " : " SHARED "); probe_s(s->name);
        probe_s(", "); probe_dec((LONG)s->len);
        probe_s(": ");
        for (k = 0; k < (LONG)s->len && k < 24; k++)
            probe_ch(s->value[k] < ' ' ? '.' : s->value[k]);
        probe_ch('\n');
    }
    if (!g_count)
        probe_s("none\n");
    probe_flush();
}

static void create(void)
{
    g_child = CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"probe child", g_tag, g_value, TAG_DONE);
}

static void look(const char *what)
{
    P_SECTION(what);
    create();
    if (!g_child)
        return;
    Wait(SIGBREAKF_CTRL_E);
    Delay(2);
    show();
}

/* a task has no variables */
static void task(void)
{
    g_child = CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"probe child", NP_Input, 0, NP_Output, 0,
                                NP_CurrentDir, 0, NP_HomeDir, 0, NP_CloseInput, FALSE, NP_CloseOutput, FALSE,
                                NP_CopyVars, TRUE, TAG_DONE);
    if (!g_child)
        Signal((struct Task *)g_me, SIGBREAKF_CTRL_E);
}

static void by_a_task(void)
{
    static struct Task t;
    static ULONG stack[2048];

    P_SECTION("created by a task");
    t.tc_SPLower = stack;
    t.tc_SPUpper = stack + 2048;
    t.tc_SPReg = t.tc_SPUpper;
    t.tc_Node.ln_Type = NT_TASK;
    t.tc_Node.ln_Name = "probe task";
    g_count = 0;
    AddTask(&t, (APTR)task, NULL);
    Wait(SIGBREAKF_CTRL_E);
    Delay(2);
    P_BOOL("a process", g_child != NULL);
    show();
}

static void by_createproc(void)
{
    static ULONG segment[4];
    ULONG *s = (ULONG *)(((ULONG)segment + 3) & ~3);    /* next segment, code */

    P_SECTION("CreateProc()");
    s[0] = 0;
    s[1] = 0x4ef90000 | ((ULONG)child >> 16);           /* jmp child */
    s[2] = (ULONG)child << 16;
    CacheClearU();
    if (!CreateProc("probe child", 0, MKBADDR(s), 8192))
        return;
    Wait(SIGBREAKF_CTRL_E);
    Delay(2);
    show();
}

static void type_file(const char *name)
{
    char b[200];
    BPTR f = Open((STRPTR)name, MODE_OLDFILE);
    LONG n = f ? Read(f, b, sizeof(b) - 1) : -1;

    if (f)
        Close(f);
    b[n < 0 ? 0 : n] = 0;
    probe_s(n < 0 ? "no file\n" : b);
    DeleteFile((STRPTR)name);
    probe_flush();
}

static void by_the_shell(const char *what, const char *line)
{
    BPTR in = Open("NIL:", MODE_OLDFILE), out = Open("NIL:", MODE_NEWFILE);

    P_SECTION(what);
    SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, TAG_DONE);
    Close(in);
    Close(out);
    Delay(50);
    type_file("T:copyvars");
}

int main(void)
{
    char b[80];

    g_me = (struct Process *)FindTask(NULL);
    while (first(g_me)->lv_Node.ln_Succ)        /* what the shell has set */
        DeleteVar(first(g_me)->lv_Node.ln_Name, GVF_LOCAL_ONLY | (first(g_me)->lv_Node.ln_Type & 0x7f));
    look("no variables");
    SetVar("text", "some words", -1, GVF_LOCAL_ONLY);
    SetVar("number", "42", -1, GVF_LOCAL_ONLY);
    SetVar("binary", "a\0b\nc", 5, GVF_LOCAL_ONLY | GVF_BINARY_VAR | GVF_DONT_NULL_TERM);
    SetVar("nobinary", "a\nb", 3, GVF_LOCAL_ONLY | GVF_BINARY_VAR);
    SetVar("nobinary", "text", -1, GVF_LOCAL_ONLY);
    SetVar("rebinary", "text", -1, GVF_LOCAL_ONLY);
    SetVar("rebinary", "a\nb", 3, GVF_LOCAL_ONLY | GVF_BINARY_VAR);
    SetVar("empty", "", 0, GVF_LOCAL_ONLY);
    SetVar("say", "Echo >T:copyvars alias", -1, GVF_LOCAL_ONLY | LV_ALIAS);
    SetVar("ignored", "not seen", -1, GVF_LOCAL_ONLY);
    {
        struct LocalVar *v = FindVar("ignored", LV_VAR);

        if (v)
            v->lv_Node.ln_Type |= LVF_IGNORE;
    }
    look("without the tag");
    g_tag = NP_CopyVars;
    g_value = TRUE;
    look("TRUE");
    g_value = FALSE;
    look("FALSE");
    P_LONG("the creator's own", GetVar("number", b, sizeof(b), GVF_LOCAL_ONLY));
    P_STR("number", b);
    P_LONG("text", GetVar("text", b, sizeof(b), GVF_LOCAL_ONLY));
    by_createproc();
    by_a_task();
    by_the_shell("System(), variable", "Echo >T:copyvars $number");
    by_the_shell("System(), alias", "say");
    by_the_shell("Run, variable", "Run >NIL: Echo >T:copyvars $number");
    by_the_shell("Run, alias", "Run >NIL: say");
    return 0;
}
