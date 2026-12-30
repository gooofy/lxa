/*
 * Probe (Task S20): the flags follow D0 after NewRegion() and Seek().
 * GFA-BASIC branches on Z after the one (OBJECT.CLIP) and on N after the other
 * (LOF) without a look at D0.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/graphics.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct GfxBase *GfxBase;

/* the function at the offset with D1 to D3 and flags; 1: Z, 2: N */
ULONG call(APTR base, LONG offset, ULONG *d, ULONG ccr, ULONG *result);
__asm__(
    "    .text\n"
    "    .globl _call\n"
    "_call:\n"
    "    movem.l d2-d7/a2-a6,-(sp)\n"
    "    move.l 48(sp),a6\n"
    "    move.l 52(sp),a5\n"
    "    add.l a6,a5\n"
    "    move.l 56(sp),a0\n"
    "    movem.l (a0),d1-d3\n"
    "    move.l 64(sp),a4\n"
    "    move.l 60(sp),d0\n"
    "    move.w d0,ccr\n"
    "    jsr (a5)\n"
    "    smi d6\n"
    "    seq d7\n"
    "    move.l d0,(a4)\n"
    "    and.l #2,d6\n"
    "    and.l #1,d7\n"
    "    move.l d6,d0\n"
    "    or.l d7,d0\n"
    "    movem.l (sp)+,d2-d7/a2-a6\n"
    "    rts\n");

static void show(const char *what, APTR base, LONG offset, ULONG d1, LONG d2, LONG d3)
{
    ULONG d[3] = { d1, d2, d3 }, res, flags;
    int i;

    for (i = 0; i < 2; i++)                     /* before the call: no flag, N and Z */
    {
        flags = call(base, offset, d, i ? 0xc : 0, &res);
        probe_s(what);
        probe_s(res == 0 ? " = 0" : (LONG)res == -1 ? " = -1" : " = other");
        probe_s(((flags & 2) != 0) == ((LONG)res < 0) ? ", N follows" : ", N does not");
        probe_s(((flags & 1) != 0) == (res == 0) ? ", Z follows\n" : ", Z does not\n");
        if (base == (APTR)GfxBase && res)
            DisposeRegion((struct Region *)res);
    }
}

int main(void)
{
    ULONG *all = NULL, *m, size;
    BPTR fh;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 0);
    if (!GfxBase)
        return 20;
    show("NewRegion()", GfxBase, -516, 0, 0, 0);

    fh = Open("SYS:S/Startup-Sequence", MODE_OLDFILE);
    if (fh)
    {
        show("Seek() to 1", DOSBase, -66, fh, 1, OFFSET_BEGINNING);
        show("Seek() by 0", DOSBase, -66, fh, 0, OFFSET_CURRENT);
        show("Seek() to 0", DOSBase, -66, fh, 0, OFFSET_BEGINNING);
        show("Seek() by 0", DOSBase, -66, fh, 0, OFFSET_CURRENT);
        show("Seek() to -5", DOSBase, -66, fh, -5, OFFSET_BEGINNING);
        Close(fh);
    }

    probe_flush();
    Forbid();
    while ((size = AvailMem(MEMF_LARGEST)) >= 8 && (m = AllocMem(size, MEMF_ANY)))
    {
        m[0] = (ULONG)all;
        m[1] = size;
        all = m;
    }
    show("without memory NewRegion()", GfxBase, -516, 0, 0, 0);
    while ((m = all))
    {
        all = (ULONG *)m[0];
        FreeMem(m, m[1]);
    }
    Permit();
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
