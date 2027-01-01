/*
 * battclock.resource by its autodoc: WriteBattClock() and ResetBattClock() set
 * the clock, and it goes on from there.  The clock of the reference takes no
 * values (FS-UAE), so there is nothing to compare with; probe exec/battclock
 * has the rest.  On lxa the clock begins with the time of timer.device, and
 * what is written changes neither the system time nor anything of the host.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <dos/dos.h>
#include <resources/battclock.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static LONG g_fails;

static void check(BOOL ok, const char *what)
{
    PutStr((STRPTR)(ok ? "ok: " : "FAIL: "));
    PutStr((STRPTR)what);
    PutStr((STRPTR)"\n");
    if (!ok)
        g_fails++;
}

static void reset_clock(struct Library *base)
{
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr -6(a6)" : : "r"(a6) : "d0", "d1", "a0", "a1", "cc", "memory");
}

static ULONG read_clock(struct Library *base)
{
    register ULONG secs __asm("d0");
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr -12(a6)" : "=r"(secs) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return secs;
}

static void write_clock(struct Library *base, ULONG secs)
{
    register ULONG d0 __asm("d0") = secs;
    register struct Library *a6 __asm("a6") = base;

    __asm volatile ("jsr -18(a6)" : "+r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
}

static ULONG system_time(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return ds.ds_Days * 86400UL + ds.ds_Minute * 60UL + ds.ds_Tick / TICKS_PER_SECOND;
}

int main(void)
{
    static const ULONG times[] = { 694224000UL /* 2000 */, 0, 0x80000000UL, 0xffffff00UL };
    struct Library *base = (struct Library *)OpenResource((STRPTR)BATTCLOCKNAME);
    ULONG start, now;
    int i;

    check(base != NULL, "there is a battclock.resource");
    if (!base)
        return 10;
    start = read_clock(base);
    check(system_time() - start <= 1, "it begins with the system time");

    for (i = 0; i < 4; i++) {
        write_clock(base, times[i]);
        check(read_clock(base) - times[i] <= 1, "what was written is read");
    }
    write_clock(base, 1000);
    Delay(150);
    now = read_clock(base);
    check(now >= 1002 && now <= 1004, "three seconds later it is three seconds later");

    reset_clock(base);
    check(read_clock(base) <= 1, "after ResetBattClock() it is 1 January 1978");
    now = system_time();
    check(now - start >= 2 && now - start <= 6, "the system time went on as before");

    PutStr((STRPTR)(g_fails ? "FAILED\n" : "PASS: battclock\n"));
    return g_fails ? 10 : 0;
}
