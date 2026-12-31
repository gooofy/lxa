/*
 * HoldMemory <bytes> <command>
 *     runs the command while only so many bytes are free.
 * HoldMemory <bytes> <ticks> <library> <offset> <n> <command>
 *     the same, but only for so many ticks, from the n-th call on that anybody makes
 *     of that function of the library, whose offset is a positive number.  With the
 *     library "ticks" n is the time in ticks instead, and the offset does not count.
 * HoldMemory <bytes> break <library> <offset> <n> <command>
 *     no memory is taken: who makes that call gets Ctrl-C.
 * Returns the return code of the command, or NEVER when that call did not come.
 * For tests of what programs do then.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define NEVER 99

struct Held {
    struct Held *next;
    ULONG size;
};

static struct Held *hold(ULONG left)
{
    struct Held *all = NULL, *held;
    ULONG size;

    for (size = 1UL << 24; size >= sizeof(struct Held); size >>= 1)
        while (AvailMem(MEMF_ANY) > left + size && (held = AllocMem(size, MEMF_ANY | MEMF_NO_EXPUNGE))) {
            held->next = all;
            held->size = size;
            all = held;
        }
    return all;
}

static void give_back(struct Held *all)
{
    struct Held *held;

    while ((held = all)) {
        all = held->next;
        FreeMem(held, held->size);
    }
}

/* What the function's calls go through: the one that makes calls_left 0 wakes the
 * holder, whose priority is higher. */
extern void counted_call(void);
volatile LONG calls_left asm("_calls_left");
struct Task *holder asm("_holder");
struct Task *caller asm("_caller");
APTR old_function asm("_old_function");

asm("   .text\n"
    "   .even\n"
    "   .globl _counted_call\n"
    "_counted_call:\n"
    "   subq.l #1,_calls_left\n"
    "   jne 1f\n"
    "   movem.l d0-d1/a0-a1/a6,-(sp)\n"
    "   move.l _holder,a1\n"
    "   move.l #4096,d0\n"              /* SIGBREAKF_CTRL_C */
    "   move.l 4.w,a6\n"
    "   move.l 276(a6),_caller\n"      /* ThisTask */
    "   jsr -324(a6)\n"                 /* Signal() */
    "   movem.l (sp)+,d0-d1/a0-a1/a6\n"
    "1: move.l _old_function,-(sp)\n"
    "   rts\n");

static struct Task *g_main;
static ULONG g_left;
static BOOL g_break;
static LONG g_ticks, g_start;           /* g_start: ticks before it begins, or -1: with the call */
static volatile BOOL g_came, g_over;

static void hold_for_a_while(void)
{
    LONG t;

    if (g_start < 0)
        Wait(SIGBREAKF_CTRL_C);
    for (t = 0; t < g_start && !g_over; t++)
        Delay(1);
    if (!g_over) {
        struct Held *all;

        g_came = TRUE;
        if (g_break)
            Signal(caller, SIGBREAKF_CTRL_C);
        else {
            all = hold(g_left);
            Delay(g_ticks);
            give_back(all);
        }
    }
    while (!g_over)
        Wait(SIGBREAKF_CTRL_C);
    Forbid();                           /* until this process is gone */
    Signal(g_main, SIGBREAKF_CTRL_F);
}

static const char *words(int argc, char **argv, int from)
{
    static char text[256];

    for (; from < argc; from++) {
        strncat(text, argv[from], sizeof(text) - strlen(text) - 2);
        strcat(text, " ");
    }
    return text;
}

int main(int argc, char **argv)
{
    struct Library *lib = NULL;
    LONG code = 20, offset;

    if (argc < 3)
        return 0;
    g_left = strtoul(argv[1], NULL, 10);
    g_break = !strcmp(argv[2], "break");
    if (!g_break && (argv[2][0] < '0' || argv[2][0] > '9')) {
        const char *command = words(argc, argv, 2);
        struct Held *all = hold(g_left);

        code = SystemTagList((STRPTR)command, NULL);
        give_back(all);
        return code;
    }
    if (argc < 7)
        return 20;
    g_ticks = atoi(argv[2]);
    offset = -atoi(argv[4]);
    calls_left = atoi(argv[5]);
    g_start = -1;
    if (!strcmp(argv[3], "ticks"))
        g_start = calls_left;
    else if (!(lib = OpenLibrary((STRPTR)argv[3], 0)))
        return 20;
    g_main = FindTask(NULL);
    SetSignal(0, SIGBREAKF_CTRL_F);
    holder = (struct Task *)CreateNewProcTags(NP_Entry, (ULONG)hold_for_a_while, NP_Priority, 10, NP_StackSize, 8192, TAG_END);
    if (holder) {
        if (lib) {
            Forbid();
            old_function = SetFunction(lib, offset, (APTR)counted_call);
            Permit();
        }
        code = SystemTagList((STRPTR)words(argc, argv, 6), NULL);
        if (lib)
            SetFunction(lib, offset, old_function);
        g_over = TRUE;
        Signal((struct Task *)holder, SIGBREAKF_CTRL_C);
        Wait(SIGBREAKF_CTRL_F);
        if (!g_came)
            code = NEVER;
    }
    CloseLibrary(lib);
    return code;
}
