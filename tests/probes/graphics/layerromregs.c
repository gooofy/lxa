/*
 * Probe: which scratch registers LockLayerRom(), UnlockLayerRom() and
 * AttemptLockLayerRom() keep.  The layer comes in A5.
 */
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Window *w;
static volatile int g_step;
ULONG r[4];
ULONG in[4] = { 0x11111111, 0x22222222, 0x33333333, 0x44444444 };

/* call(lvo, layer) */
extern void call(LONG lvo, APTR layer);
asm(".text\n\t.even\n"
    "_call:\n\t"
    "movem.l d2-d7/a2-a6,-(sp)\n\t"
    "movem.l 48(sp),d2/a5\n\t"
    "move.l _GfxBase,a6\n\t"
    "lea 0(a6,d2.l),a4\n\t"
    "movem.l _in,d0-d1/a0-a1\n\t"
    "jsr (a4)\n\t"
    "movem.l d0-d1/a0-a1,_r\n\t"
    "movem.l (sp)+,d2-d7/a2-a6\n\t"
    "rts\n");

static void test(const char *name, LONG lvo)
{
    static const char *const regs[] = { " d0 ", " d1 ", " a0 ", " a1 " };
    int i;

    call(lvo, w->WLayer);
    probe_s(name);
    for (i = 0; i < 4; i++) {
        probe_s(regs[i]);
        if (lvo == -654 && i == 0)
            probe_s(r[0] == 0 ? "0" : r[0] == 1 ? "1" : "other");
        else
            probe_s(r[i] == in[i] ? "kept" : "changed");
    }
    probe_ch('\n');
}

static void holder(void)
{
    call(-432, w->WLayer);
    g_step = 1;
    while (g_step == 1)
        Delay(1);
    call(-438, w->WLayer);
    g_step = 3;
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    w = OpenWindowTags(NULL, WA_Width, 100, WA_Height, 50, TAG_END);
    test("LockLayerRom", -432);
    test("LockLayerRom, again", -432);
    test("AttemptLockLayerRom, again", -654);
    test("UnlockLayerRom", -438);
    test("UnlockLayerRom", -438);
    test("UnlockLayerRom, last", -438);
    test("AttemptLockLayerRom", -654);
    test("UnlockLayerRom, last", -438);
    CreateNewProcTags(NP_Entry, (ULONG)holder, NP_StackSize, 8192, TAG_END);
    while (g_step != 1)
        Delay(1);
    test("AttemptLockLayerRom, not free", -654);
    g_step = 2;
    while (g_step != 3)
        Delay(1);
    CloseWindow(w);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
