/*
 * HoldMemory <bytes> <command>: runs the command while so little memory is free,
 * and returns its return code.  With a number in place of the command it only
 * waits for so many ticks.  For tests of what programs do then.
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

struct Held {
    struct Held *next;
    ULONG size;
};

int main(int argc, char **argv)
{
    static char command[256];
    struct Held *all = NULL, *held;
    ULONG left, size;
    LONG code;
    int i;

    if (argc < 3)
        return 0;
    left = strtoul(argv[1], NULL, 10);
    for (i = 2; i < argc; i++) {
        strncat(command, argv[i], sizeof(command) - strlen(command) - 2);
        strcat(command, " ");
    }
    for (size = 1UL << 24; size >= sizeof(struct Held); size >>= 1)
        while (AvailMem(MEMF_ANY) > left + size && (held = AllocMem(size, MEMF_ANY | MEMF_NO_EXPUNGE))) {
            held->next = all;
            held->size = size;
            all = held;
        }
    code = 0;
    if (argv[2][0] >= '0' && argv[2][0] <= '9')
        Delay(atoi(argv[2]));
    else
        code = SystemTagList((STRPTR)command, NULL);
    while ((held = all)) {
        all = held->next;
        FreeMem(held, held->size);
    }
    return code;
}
