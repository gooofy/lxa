/*
 * Probe (Phase 281): two tasks open a disk library while some processes
 * read files, with many different timings.  Nobody may sleep forever in a
 * file operation, both openers get the same base, and it is in memory
 * once.  The rounds are bounded: a hang shows as "finished = FALSE".
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"
#include "subtask.h"

#define ROUNDS  60
#define READERS 6

static const char *const names[] = { "asl.library", "commodities.library", "iffparse.library" };
static const char *volatile g_name;
static struct Library *volatile g_lib[2];
static volatile LONG g_wait[2], g_done, g_stop, g_readers, g_reads, g_bad, g_index;

static void spin(LONG n)
{
    volatile LONG i;

    for (i = 0; i < n; i++)
        ;
}

static void open_one(int n)
{
    spin(g_wait[n]);
    g_lib[n] = OpenLibrary((STRPTR)g_name, 37);
    Forbid();                       /* until the task is gone */
    g_done++;
}

static void opener0(void) { open_one(0); }
static void opener1(void) { open_one(1); }

/* small reads, from RAM: and from disk: with several readers the CPU is
 * always busy, and the ticker often takes it from a task that is about to
 * sleep in a file operation, until after the end of that operation */
static void reader(void)
{
    static UBYTE buf[READERS][16];
    LONG me;
    BPTR fh;

    Forbid();
    me = g_index++;
    g_readers++;
    Permit();
    fh = Open((STRPTR)(me & 3 ? "T:loadrace.dat" : "LIBS:asl.library"), MODE_OLDFILE);
    while (fh && !g_stop) {
        Seek(fh, (g_reads & 15) * 16, OFFSET_BEGINNING);
        if (Read(fh, buf[me], 16) != 16)
            g_bad++;
        g_reads++;
    }
    if (fh)
        Close(fh);
    Forbid();
    g_readers--;
}

/* a task of higher priority that takes the CPU for some milliseconds at
 * every VBlank, wherever the others are */
static void ticker(void)
{
    g_readers++;
    while (!g_stop) {
        Delay(1);
        spin(4000);
    }
    Forbid();
    g_readers--;
}

static int nodes(const char *name)
{
    struct Node *x;
    int c = 0;

    Forbid();
    for (x = SysBase->LibList.lh_Head; x->ln_Succ; x = x->ln_Succ) {
        const char *a = x->ln_Name, *b = name;
        while (*a && *a == *b)
            a++, b++;
        if (*a == *b)
            c++;
    }
    Permit();
    return c;
}

static BOOL reached(volatile LONG *v, LONG want)
{
    int i;

    for (i = 0; i < 250 && *v != want; i++)     /* 5 s */
        Delay(1);
    return *v == want;
}

int main(void)
{
    static UBYTE data[1024];
    BPTR fh;
    LONG r, two = 0, differ = 0, failed = 0;
    BOOL ok = TRUE;

    fh = Open((STRPTR)"T:loadrace.dat", MODE_NEWFILE);
    if (!fh)
        return 20;
    Write(fh, data, sizeof(data));
    Close(fh);
    for (r = 0; r < READERS; r++)
        CreateNewProcTags(NP_Entry, (ULONG)reader, NP_Priority, 0, NP_Name, (ULONG)"reader", TAG_DONE);
    CreateNewProcTags(NP_Entry, (ULONG)ticker, NP_Priority, 5, NP_Name, (ULONG)"ticker", TAG_DONE);
    /* readers alone first */
    Delay(100);

    for (r = 0; r < ROUNDS && ok; r++) {
        struct Task *t0, *t1;
        APTR p = AllocMem(0x7ffffff0, MEMF_ANY);        /* expunge */

        if (p)
            FreeMem(p, 0x7ffffff0);
        g_name = names[r % 3];
        g_lib[0] = g_lib[1] = NULL;
        g_done = 0;
        g_wait[0] = (r * 37) % 500;
        g_wait[1] = (r * 91) % 1300;
        t0 = start_task("opener 0", opener0, 0);
        t1 = start_task("opener 1", opener1, 0);
        ok = reached(&g_done, 2);
        if (!ok)
            break;
        if (!g_lib[0] || !g_lib[1])
            failed++;
        if (g_lib[0] != g_lib[1])
            differ++;
        if (nodes(g_name) != 1)
            two++;
        CloseLibrary(g_lib[0]);
        CloseLibrary(g_lib[1]);
        free_task(t0);
        free_task(t1);
    }
    P_BOOL("every opener finished", ok);
    P_LONG("rounds with an open that failed", failed);
    P_LONG("rounds with different bases", differ);
    P_LONG("rounds with not one node", two);
    g_stop = 1;
    P_BOOL("every reader finished", reached(&g_readers, 0));
    P_BOOL("they have read", g_reads > 20);
    P_LONG("failed reads", g_bad);
    DeleteFile((STRPTR)"T:loadrace.dat");
    return 0;
}
