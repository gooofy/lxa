/*
 * What is written to PRT:, PAR: and SER: is discarded and costs no time, whatever
 * file had the host's descriptor before.  Not a probe: AmigaOS 3.1 waits for a
 * printer.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/dos.h>
#include <stdio.h>

static LONG ticks(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return ds.ds_Minute * 60 * TICKS_PER_SECOND + ds.ds_Tick;
}

static LONG writes(BPTR fh)
{
    LONG start = ticks();
    int i;

    for (i = 0; i < 300; i++)
        Write(fh, (APTR)"x", 1);
    return ticks() - start;
}

int main(void)
{
    static const char *names[] = { "PRT:", "PAR:", "SER:" };
    static const char *files[] = { "RAM:discardcost", "SYS:discardcost" };
    LONG file, t;
    int i, k, ok = 1;
    BPTR fh;

    for (k = 0; k < 2; k++)
        for (i = 0; i < 3; i++) {
            /* the next file gets the descriptor that this one had */
            if (!(fh = Open((STRPTR)files[k], MODE_NEWFILE)))
                return 20;
            file = writes(fh);
            Close(fh);
            DeleteFile((STRPTR)files[k]);
            if (!(fh = Open((STRPTR)names[i], MODE_NEWFILE)))
                return 20;
            t = writes(fh);
            Close(fh);
            printf("%s after %s: %s\n", names[i], files[k], t <= 2 && file > 10 * t ? "ok" : "slow");
            if (t > 2 || file <= 10 * t) {
                printf("  %ld ticks, the file %ld\n", (long)t, (long)file);
                ok = 0;
            }
        }
    printf("%s: discardcost\n", ok ? "PASS" : "FAIL");
    return 0;
}
