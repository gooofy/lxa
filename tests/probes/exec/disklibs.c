/*
 * Probe (Phase 281): the life of a library that AmigaOS 3.1 loads from LIBS:
 * - loaded by OpenLibrary() (IoErr() of the caller stays as it was), also
 *   for a plain task, which has no Process fields behind its Task structure
 *   (and only 4 KB of stack here);
 * - a version it does not have: NULL, and it does not stay in memory;
 * - kept in memory after the last CloseLibrary() until RemLibrary() or an
 *   allocation that fails (not one with MEMF_NO_EXPUNGE) expunges it;
 * - RemLibrary() while it is open: expunged by the last CloseLibrary();
 * - its memory comes back; opened again it is loaded again;
 * - once loaded it is found whatever drawer the name has, not loaded and
 *   without a file: NULL.
 * locale.library is never expunged: it stays patched into the system.
 *
 * Not printed: lib_OpenCnt.  3.1's asl, commodities and locale keep a count
 * of their own and leave lib_OpenCnt at 0.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"
#include "subtask.h"

static struct Library *find(const char *name)
{
    struct Library *l;

    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, (STRPTR)name);
    Permit();
    return l;
}

/* RemLibrary() returns D0 although its prototype says VOID */
static ULONG remlibrary(struct Library *lib)
{
    register ULONG d0 __asm("d0");
    register struct Library *a1 __asm("a1") = lib;
    register struct ExecBase *a6 __asm("a6") = SysBase;
    __asm volatile("jsr -402(a6)" : "=r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
    return d0;
}

static void failing_alloc(ULONG flags)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY | flags);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

static struct Task *g_main;
static const char *g_name;
static struct Library *volatile g_lib;

/* what a Process would have behind its Task structure is something else in
 * a plain task: nobody may read or write it, and 4 KB of stack suffice */
#define TASK_PATTERN 0xa5
#define TASK_GUARD   256

static void fill_guard(struct Task *t)
{
    UBYTE *p = ((struct SubTask *)t)->stack;
    int i;

    for (i = 0; i < TASK_GUARD; i++)
        p[i] = TASK_PATTERN;
}

static BOOL guard_ok(struct Task *t)
{
    UBYTE *p = ((struct SubTask *)t)->stack;
    int i;

    for (i = 0; i < TASK_GUARD; i++)
        if (p[i] != TASK_PATTERN)
            return FALSE;
    return TRUE;
}

static void opener(void)
{
    fill_guard(FindTask(NULL));
    g_lib = OpenLibrary((STRPTR)g_name, 37);
    Forbid();                       /* until the task is gone */
    Signal(g_main, SIGBREAKF_CTRL_F);
}

int main(void)
{
    static const char *const libs[] = {
        "asl.library", "commodities.library", "iffparse.library", "locale.library",
    };
    static char path[48];
    int i, k;

    {
        struct Library *l;
        LONG err;

        P_SECTION("no such library");
        SetIoErr(1234);
        l = OpenLibrary((STRPTR)"lxaprobe-missing.library", 0);
        err = IoErr();
        P_NULL("OpenLibrary", l);
        P_LONG("IoErr", err);
    }

    g_main = FindTask(NULL);
    {
        struct Task *t;

        P_SECTION("no such library, from a task");
        g_name = "lxaprobe-missing.library";
        SetSignal(0, SIGBREAKF_CTRL_F);
        t = start_task("opener", opener, 0);
        Wait(SIGBREAKF_CTRL_F);
        P_NULL("OpenLibrary", g_lib);
        P_BOOL("the memory behind its Task is untouched", guard_ok(t));
        free_task(t);
    }
    for (i = 0; i < (int)(sizeof(libs) / sizeof(libs[0])); i++) {
        const char *name = libs[i];
        struct Library *l, *l2;
        struct Task *t;
        ULONG before;
        LONG err;

        P_SECTION(name);
        failing_alloc(0);
        P_BOOL("in memory after a failed allocation", find(name) != NULL);

        SetIoErr(1234);
        l = OpenLibrary((STRPTR)name, 99);
        err = IoErr();              /* the output below changes it */
        P_NULL("OpenLibrary(99)", l);
        P_LONG("IoErr", err);
        P_BOOL("in memory", find(name) != NULL);
        SetIoErr(1234);
        l = OpenLibrary((STRPTR)name, 37);
        err = IoErr();
        P_LONG("IoErr after OpenLibrary(37)", err);
        if (!l)
            continue;
        P_BOOL("the base is the one in LibList", l == find(name));
        P_LONG("lib_Version", l->lib_Version);
        l2 = OpenLibrary((STRPTR)name, 0);
        P_BOOL("second OpenLibrary: same base", l == l2);
        CloseLibrary(l2);
        CloseLibrary(l);
        P_BOOL("in memory when closed", find(name) != NULL);

        k = 0;
        for (; "RAM:none/"[k]; k++)
            path[k] = "RAM:none/"[k];
        {
            int j = 0;
            do
                path[k++] = name[j];
            while (name[j++]);
        }
        l = OpenLibrary((STRPTR)path, 0);
        P_NULL("OpenLibrary(RAM:none/<name>) when in memory", l);
        if (l)
            CloseLibrary(l);
        failing_alloc(MEMF_NO_EXPUNGE);
        P_BOOL("in memory after a failed MEMF_NO_EXPUNGE allocation", find(name) != NULL);
        failing_alloc(0);
        P_BOOL("in memory after a failed allocation", find(name) != NULL);
        l = OpenLibrary((STRPTR)path, 0);
        P_NULL("OpenLibrary(RAM:none/<name>) after that", l);
        if (l)
            CloseLibrary(l);

        before = AvailMem(MEMF_ANY);
        l = OpenLibrary((STRPTR)name, 37);
        CloseLibrary(l);
        P_BOOL("RemLibrary when closed returns non-zero", remlibrary(l) != 0);
        P_BOOL("in memory", find(name) != NULL);
        P_BOOL("all its memory is free", AvailMem(MEMF_ANY) >= before);

        l = OpenLibrary((STRPTR)name, 37);
        P_BOOL("RemLibrary when open returns non-zero", remlibrary(l) != 0);
        P_BOOL("in memory", find(name) != NULL);
        P_BOOL("LIBF_DELEXP", l->lib_Flags & LIBF_DELEXP);
        CloseLibrary(l);
        P_BOOL("in memory after CloseLibrary", find(name) != NULL);
        P_BOOL("all its memory is free", AvailMem(MEMF_ANY) >= before);

        g_name = name;
        g_lib = NULL;
        SetSignal(0, SIGBREAKF_CTRL_F);
        t = start_task("opener", opener, 0);
        Wait(SIGBREAKF_CTRL_F);
        P_NULL("OpenLibrary from a task", g_lib);
        P_BOOL("the memory behind its Task is untouched", guard_ok(t));
        free_task(t);
        if (g_lib)
            CloseLibrary(g_lib);
        failing_alloc(0);
    }
    return 0;
}
