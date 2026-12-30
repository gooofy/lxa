/*
 * Probe (Phase 292): formatted output when all memory is taken.  A file whose buffer
 * is there takes it, also more than one line and more than a hundred characters; one
 * that has none yet does not, and IoErr() stays as it was.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

struct block { struct block *next; ULONG size; };

static struct block *blocks;

int main(void)
{
    static const char hundred[] = "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789";
    BPTR used = Open((STRPTR)"T:used", MODE_NEWFILE), fresh = Open((STRPTR)"T:fresh", MODE_NEWFILE);
    LONG lines, number, too, none, err, args[2];
    static char text[300];
    struct block *b;
    ULONG size;

    FPuts(used, (STRPTR)"first\n");
    for (size = 0x4000000; size >= 16; size >>= 1)
        while ((b = AllocMem(size, MEMF_ANY)) != NULL) {
            b->next = blocks;
            b->size = size;
            blocks = b;
        }
    args[0] = -5;
    args[1] = (LONG)"text";
    number = VFPrintf(used, (STRPTR)"%ld %s\n", args);
    args[0] = args[1] = (LONG)hundred;
    lines = VFPrintf(used, (STRPTR)"%s\n%s\n", args);
    too = VFPrintf(used, (STRPTR)"", args);
    SetIoErr(0);
    none = VFPrintf(fresh, (STRPTR)"%s\n", args);
    err = IoErr();
    while ((b = blocks) != NULL) {
        blocks = b->next;
        FreeMem(b, b->size);
    }

    P_LONG("a number and a text", number);
    P_LONG("two long lines", lines);
    P_LONG("nothing", too);
    P_LONG("a file without a buffer", none);
    P_LONG(" IoErr()", err);
    Close(fresh);
    Close(used);
    used = Open((STRPTR)"T:used", MODE_OLDFILE);
    P_LONG("in the file", Read(used, text, sizeof(text) - 1));
    P_STR("text", text);
    Close(used);
    DeleteFile((STRPTR)"T:used");
    DeleteFile((STRPTR)"T:fresh");
    return 0;
}
