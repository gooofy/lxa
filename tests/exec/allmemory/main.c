/*
 * All memory is taken, as in the probes exec/allmem*, but every long of it is looked
 * at.  Then System() with every amount of memory between none and enough, downwards
 * and upwards, waiting and not: it comes back each time, with 0, 10 or -1 and in the
 * two latter cases with "not enough memory", and no memory is lost.
 */
#define ALLMEM_STEP 1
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

static void rounds(struct Window *w, struct Window *over)
{
    ULONG before = 0, keep;
    LONG bad = 0, i;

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
}

int main(void)
{
    LONG rc = allmem(rounds);

    return rc ? rc : fails ? 20 : 0;
}
