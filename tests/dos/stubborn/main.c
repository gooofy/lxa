/*
 * A program that cannot be quit (rdd restart tests, Phase 280): no window and
 * so no close gadget, and CTRL-C is ignored.  It ends by itself after 11 s:
 * longer than a restart waits (5 s), shorter than suite-ref's timeout (20 s).
 */
#include <exec/types.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include <stdio.h>

extern struct DosLibrary *DOSBase;

/* libnix polls CTRL-C in stdio calls and would exit */
void __chkabort(void)
{
}

int main(void)
{
    int i;

    printf("stubborn: running\n");
    fflush(stdout);
    for (i = 0; i < 55; i++)
        Delay(10);
    printf("stubborn: done\n");
    return 0;
}
