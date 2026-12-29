/*
 * Probe (Task S12e): which time of the day C:SetDate gives a file when it is
 * told a date only, and which day when it is told a time only.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include "probe.h"

static struct FileInfoBlock __attribute__((aligned(4))) fib;

static void set(const char *what)
{
    char cmd[80] = "SetDate T:setdatetime ", *p = cmd + 22;
    struct DateStamp before, after, *is = &fib.fib_Date;
    BPTR lock;

    while ((*p++ = *what++))
        ;
    DateStamp(&before);
    SystemTags((STRPTR)cmd, TAG_END);
    DateStamp(&after);
    lock = Lock((STRPTR)"T:setdatetime", SHARED_LOCK);
    if (!lock || !Examine(lock, &fib))
        probe_s("no file\n");
    UnLock(lock);
    probe_s(cmd + 22);
    probe_s(is->ds_Days >= before.ds_Days && is->ds_Days <= after.ds_Days ? ": today" : ": another day");
    if (is->ds_Minute * 3000 + is->ds_Tick + 50 >= before.ds_Minute * 3000 + before.ds_Tick &&
        is->ds_Minute * 3000 + is->ds_Tick <= after.ds_Minute * 3000 + after.ds_Tick)
        probe_s(", now\n");
    else {
        probe_s(", minute "); probe_dec(is->ds_Minute);
        probe_ch('\n');
    }
}

int main(void)
{
    BPTR file = Open((STRPTR)"T:setdatetime", MODE_NEWFILE);

    if (!file)
        return 20;
    Close(file);
    Delay(120);                 /* the clocks start at midnight */
    set("");
    set("01-jan-23");
    set("10:00");
    set("01-jan-23 10:00");
    DeleteFile((STRPTR)"T:setdatetime");
    return 0;
}
