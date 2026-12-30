/*
 * CreateNewProc() without memory in the middle: with every amount of memory, from
 * none to enough, it returns either a process with copies of all its creator's
 * variables, or NULL with ERROR_NO_FREE_STORE, and nothing is lost.  Only lxa: 3.1
 * loses memory then, or hangs (probe dos/copyvars).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <clib/alib_protos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define ROOM  24000                     /* enough for a process */
#define STEP  8
#define HOGS  400

static struct Task *me;
static LONG seen;
static APTR hog[HOGS];
static ULONG size[HOGS];

static void child(void)
{
    struct Process *p = (struct Process *)FindTask(NULL);
    struct Node *n;

    seen = 0;
    for (n = (struct Node *)p->pr_LocalVars.mlh_Head; n->ln_Succ; n = n->ln_Succ)
        seen++;
    Forbid();
    Signal(me, SIGBREAKF_CTRL_E);
}

static struct Process *create(BOOL cli)
{
    struct TagItem tags[] = {{NP_Entry, (ULONG)child}, {NP_Name, (ULONG)"child"}, {NP_StackSize, 8192},
                             {NP_Cli, cli}, {NP_Arguments, (ULONG)"words\n"}, {NP_Input, 0}, {TAG_DONE, 0}};

    SetIoErr(0);
    return CreateNewProc(tags);
}

static int test(BOOL cli, LONG variables)
{
    UBYTE *room;
    LONG n, left, before, made = 0, failed = 0, bad = 0;

    if (create(cli))                    /* what stays after the first one */
        Wait(SIGBREAKF_CTRL_E);
    Delay(5);
    room = AllocMem(ROOM, MEMF_CLEAR);
    for (n = 0; n < HOGS && (size[n] = AvailMem(MEMF_LARGEST)); n++)
        hog[n] = AllocMem(size[n], MEMF_ANY);
    AllocMem(100000, MEMF_ANY);         /* libraries go now, not later */
    for (left = STEP; room && left <= ROOM; left += STEP)
    {
        struct Process *p;

        FreeMem(room, left);
        before = AvailMem(MEMF_ANY);
        p = create(cli);
        if (p)
        {
            Wait(SIGBREAKF_CTRL_E);
            made++;
            bad += seen != variables;
        }
        else
        {
            failed++;
            bad += IoErr() != ERROR_NO_FREE_STORE;
        }
        bad += AvailMem(MEMF_ANY) != before;
        if (!AllocAbs(left, room))
        {
            bad++;
            room = NULL;
        }
        if (made == 3)                  /* enough from here on */
            break;
    }
    while (n-- > 0)
        FreeMem(hog[n], size[n]);
    if (room)
        FreeMem(room, ROOM);
    Printf((STRPTR)"%s: %s, %s, %ld wrong\n", (LONG)(cli ? "with a CLI" : "without a CLI"),
           (LONG)(failed > 1000 ? "failed first" : "FAILED TOO SELDOM"), (LONG)(made == 3 ? "then made" : "NEVER MADE"), bad);
    return bad || made != 3 || failed <= 1000;
}

int main(void)
{
    struct Process *p = (struct Process *)FindTask(NULL);
    struct Node *n;
    LONG variables = 0;
    int rc;

    me = FindTask(NULL);
    SetVar((STRPTR)"one", (STRPTR)"a value", -1, GVF_LOCAL_ONLY);
    SetVar((STRPTR)"nothing", (STRPTR)"", 0, GVF_LOCAL_ONLY);
    SetVar((STRPTR)"say", (STRPTR)"Echo", -1, GVF_LOCAL_ONLY | LV_ALIAS);
    SetVar((STRPTR)"longer", (STRPTR)"a value that is much longer than the others", -1, GVF_LOCAL_ONLY);
    for (n = (struct Node *)p->pr_LocalVars.mlh_Head; n->ln_Succ; n = n->ln_Succ)
        variables++;
    rc = test(FALSE, variables);
    rc |= test(TRUE, variables);
    PutStr((STRPTR)(rc ? "FAIL\n" : "PASS\n"));
    return rc ? RETURN_FAIL : 0;
}
