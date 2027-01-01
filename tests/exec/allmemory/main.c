/*
 * All memory is taken, as in the probes exec/allmem*, but every long of it is looked
 * at.  Then System() with every amount of memory between none and enough, downwards
 * and upwards, waiting and not: it comes back each time, with 0, 10 or -1 and in the
 * two latter cases with "not enough memory", and no memory is lost.  When it is -1
 * and there was a process (probe dos/sysnomem), that had a CLI and has released the
 * lock of NP_CurrentDir, but not the path of NP_Path.  The same with a command in
 * backticks: the line runs with what the command wrote, or not at all.
 */
#define ALLMEM_STEP 1
#include <string.h>
#include "../../probes/allmem.h"

static LONG fails;

static void check(BOOL ok, const char *what)
{
    Printf((STRPTR)"%s: %s\n", (ULONG)(ok ? "PASS" : "FAIL"), (ULONG)what);
    if (!ok)
        fails++;
}

static void check_round(const char *what, ULONG min, ULONG flags, struct Window *w, struct Window *over)
{
    ULONG before = AvailMem(flags);

    Printf((STRPTR)"%s\n", (ULONG)what);
    take(min, flags);
    fill();
    check(AvailMem(flags | MEMF_LARGEST) < min, "it is all taken");
    disturb(w, over);
    check(damaged() == 0, "nobody writes into it");
    if (flags == MEMF_ANY) {
        check(LoadSeg((STRPTR)"C:Dir") == 0 && IoErr() == ERROR_NO_FREE_STORE, "LoadSeg() fails");
        check(System((STRPTR)"Echo", NULL) == -1 && IoErr() == ERROR_NO_FREE_STORE, "System() fails");
        check(open_window(60, 90, "third") == NULL, "OpenWindow() fails");
        check(damaged() == 0, "nor do they");
    }
    give();
    Delay(5);
    check(AvailMem(flags) + 1024 > before, "the memory is back");
}

static void system_with(ULONG keep, BOOL asynch, LONG *bad)
{
    APTR room = keep ? AllocMem(keep, MEMF_ANY) : NULL;
    BPTR in = asynch ? Open((STRPTR)"NIL:", MODE_OLDFILE) : 0;
    BPTR out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    LONG rc, err;

    take(8, MEMF_ANY);
    if (room)
        FreeMem(room, keep);
    rc = SystemTags((STRPTR)"Echo x", SYS_Input, in, SYS_Output, out, SYS_Asynch, asynch, TAG_DONE);
    err = IoErr();
    if (rc == 0 && asynch)
        Delay(10);                      /* what it gets, it gets now */
    give();
    if (rc == 0 && asynch)
        Delay(5);
    if (rc != 0 && ((rc != -1 && rc != 10) || err != ERROR_NO_FREE_STORE)) {
        Printf((STRPTR)"%ld bytes left: %ld, IoErr() %ld\n", keep, rc, err);
        (*bad)++;
    }
    if (rc == -1 || !asynch) {
        Close(in);
        Close(out);
    }
}

/* TRUE: the line ran */
static BOOL backticks_with(ULONG keep, LONG *bad)
{
    static char text[200];
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)"T:allmem.out", MODE_NEWFILE);
    APTR room = AllocMem(keep, MEMF_ANY);
    LONG rc, n = 0;

    take(8, MEMF_ANY);
    FreeMem(room, keep);
    rc = SystemTags((STRPTR)"Echo [`Echo x`]", SYS_Input, in, SYS_Output, out, TAG_DONE);
    give();
    Close(in);
    Close(out);
    out = Open((STRPTR)"T:allmem.out", MODE_OLDFILE);
    if (out) {
        n = Read(out, text, sizeof(text) - 1);
        Close(out);
    }
    text[n > 0 ? n : 0] = '\0';
    DeleteFile((STRPTR)"T:allmem.out");
    if (strcmp(text, "[x]\n") == 0 ? rc != 0 : text[0] ? rc != 10 || text[0] == '[' : rc != -1) {
        Printf((STRPTR)"%ld bytes left: backticks %ld, \"%s\"\n", keep, rc, (ULONG)text);
        (*bad)++;
    }
    return rc == 0;
}

static volatile LONG exits, clis;

static LONG at_exit(void)
{
    exits++;
    clis += ((struct Process *)FindTask(NULL))->pr_CLI != 0;
    return 0;
}

/* a lock on the drawer that may be gone is not touched: asks for one of its own */
static BOOL released(const char *drawer)
{
    BPTR all = Lock((STRPTR)drawer, EXCLUSIVE_LOCK);

    UnLock(all);
    return all != 0;
}

struct entry { BPTR next, lock; };

/* TRUE: it was -1 */
static BOOL owners(ULONG keep, LONG *bad)
{
    BPTR dir = Lock((STRPTR)"T:sysdir", SHARED_LOCK), way = Lock((STRPTR)"T:syspath", SHARED_LOCK);
    BPTR out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    struct entry *path = AllocVec(sizeof(*path), MEMF_PUBLIC);
    APTR room = AllocMem(keep, MEMF_ANY);
    BOOL dir_gone, path_gone;
    LONG rc;

    path->next = 0;
    path->lock = way;
    exits = clis = 0;
    take(64, MEMF_ANY);
    FreeMem(room, keep);
    rc = SystemTags((STRPTR)"Echo x", SYS_Output, out, NP_CurrentDir, dir, NP_Path, MKBADDR(path),
                    NP_ExitCode, (ULONG)at_exit, TAG_DONE);
    give();
    dir_gone = released("T:sysdir");
    path_gone = released("T:syspath");
    if (!dir_gone || path_gone != (rc != -1) || exits != 1 || clis != 1) {
        Printf((STRPTR)"%ld bytes left: %ld, directory %ld, path %ld, exit code %ld, CLI %ld\n",
               keep, rc, dir_gone, path_gone, exits, clis);
        (*bad)++;
    }
    if (!dir_gone)
        UnLock(dir);
    if (!path_gone) {
        UnLock(way);
        FreeVec(path);
    }
    Close(out);
    return rc == -1;
}

static void rounds(struct Window *w, struct Window *over)
{
    ULONG before = 0, keep;
    LONG bad = 0, i, failed = 0, worked = 0;

    check_round("all of it, blocks of 16 bytes and more", 16, MEMF_ANY, w, over);
    check_round("all of it, blocks of 8 bytes and more", 8, MEMF_ANY, w, over);
    check_round("chip memory", 8, MEMF_CHIP, w, over);
    check_round("fast memory", 8, MEMF_FAST, w, over);

    for (i = 0; i < 3; i++) {
        if (i == 1) {                   /* the first round also fills caches */
            Delay(10);
            before = AvailMem(MEMF_ANY);
        }
        for (keep = 90000; keep >= 1500; keep -= 1500)
            system_with(keep, i & 1, &bad);
        for (keep = 0; keep < 90000; keep += 1700)
            system_with(keep, !(i & 1), &bad);
    }
    Delay(10);
    check(bad == 0, "System() with little memory: 0, or \"not enough memory\"");
    Printf((STRPTR)"%ld bytes less than before\n", before - AvailMem(MEMF_ANY));
    check(AvailMem(MEMF_ANY) + 1024 > before, "no memory is lost");

    bad = 0;
    before = 0;
    for (keep = 20000; keep < 260000; keep += 1300) {
        if (backticks_with(keep, &bad))
            worked++;
        else
            failed++;
        if (!before) {
            Delay(10);
            before = AvailMem(MEMF_ANY);
        }
    }
    Delay(10);
    check(failed && worked, "a line with backticks fails with less, and works with more");
    check(bad == 0, "it runs with what the command wrote, or not at all");
    check(AvailMem(MEMF_ANY) + 1024 > before, "no memory is lost");

    UnLock(CreateDir((STRPTR)"T:sysdir"));
    UnLock(CreateDir((STRPTR)"T:syspath"));
    bad = failed = worked = 0;
    before = 0;
    for (keep = 6000; keep < 90000; keep += keep >= 60000 && keep < 76000 ? 200 : 4000) {
        if (owners(keep, &bad))
            failed++;
        else
            worked++;
        if (!before) {
            Delay(10);
            before = AvailMem(MEMF_ANY);
        }
    }
    Delay(10);
    check(failed && worked, "System() fails with less, and works with more");
    check(bad == 0, "what is released, what is not, and the exit code's CLI");
    check(AvailMem(MEMF_ANY) + 1024 > before, "no memory is lost");
    DeleteFile((STRPTR)"T:sysdir");
    DeleteFile((STRPTR)"T:syspath");
}

int main(void)
{
    LONG rc = allmem(rounds);

    if (!rc && !fails)
        printf("PASS: the end\n");
    return rc ? rc : fails ? 20 : 0;
}
