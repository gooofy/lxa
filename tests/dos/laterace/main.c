/*
 * Several processes use a late-binding assign (AssignLate()) for the first time at
 * the same moment, each with the DOS list locked for reading.  Each gets its lock,
 * the assign has one lock of its own and none is left over: the drawer can be
 * deleted afterwards.  Not a probe: AmigaOS 3.1 crashes, also without the locked
 * list.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>

#define TASKS 6

static volatile BOOL g_go;
static volatile int g_ready, g_done, g_locks;

static void worker(void)
{
    BPTR lock;

    Forbid();
    g_ready++;
    Permit();
    while (!g_go)
        Delay(1);
    LockDosList(LDF_ASSIGNS | LDF_READ);
    lock = Lock((STRPTR)"LATERACE:", SHARED_LOCK);
    UnLockDosList(LDF_ASSIGNS | LDF_READ);
    Forbid();
    if (lock)
        g_locks++;
    Permit();
    Delay(10);
    if (lock)
        UnLock(lock);
    Forbid();
    g_done++;
}

int main(void)
{
    struct DosList *dl;
    BPTR lock;
    int round, i, ok = 1;

    for (round = 0; round < 5; round++) {
        lock = CreateDir((STRPTR)"T:laterace");
        if (!lock) {
            printf("no drawer, error %ld\n", (long)IoErr());
            return 20;
        }
        UnLock(lock);
        g_go = FALSE;
        g_ready = g_done = g_locks = 0;
        printf("AssignLate %s, ", AssignLate((STRPTR)"LATERACE", (STRPTR)"T:laterace") ? "yes" : "no");
        for (i = 0; i < TASKS; i++)
            CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 8192, NP_Name, (ULONG)"laterace", TAG_END);
        while (g_ready < TASKS)
            Delay(1);
        g_go = TRUE;
        while (g_done < TASKS)
            Delay(1);
        printf("%d locks, ", g_locks);
        dl = LockDosList(LDF_ASSIGNS | LDF_READ);
        dl = FindDosEntry(dl, (STRPTR)"LATERACE", LDF_ASSIGNS);
        printf("type %ld, ", dl ? (long)dl->dol_Type : -1L);
        UnLockDosList(LDF_ASSIGNS | LDF_READ);
        i = AssignLock((STRPTR)"LATERACE", 0) != 0;
        printf("removed %d, ", i);
        i = DeleteFile((STRPTR)"T:laterace") != 0;
        printf("deleted %d, error %ld\n", i, i ? 0L : (long)IoErr());
        ok &= g_locks == TASKS && i;
    }
    printf("%s: laterace\n", ok ? "PASS" : "FAIL");
    return 0;
}
