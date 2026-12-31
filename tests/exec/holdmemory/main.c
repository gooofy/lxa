/*
 * HoldMemory <bytes> <command>: runs the command while so little memory is free,
 * and returns its return code.  With a number in place of the command it only
 * waits for so many ticks, and with a font's name behind that it begins when
 * somebody has loaded that font.  For tests of what programs do then.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <graphics/gfxbase.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

/* at most a minute */
static void wait_for_font(const char *name)
{
    struct GfxBase *gfx = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    struct Node *font = NULL;
    int ticks;

    for (ticks = 0; gfx && !font && ticks < 50 * 60; ticks++) {
        Forbid();
        font = FindName(&gfx->TextFonts, (STRPTR)name);
        Permit();
        if (!font)
            Delay(1);
    }
    CloseLibrary((struct Library *)gfx);
}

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
    if (argc > 3 && argv[2][0] >= '0' && argv[2][0] <= '9')
        wait_for_font(argv[3]);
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
