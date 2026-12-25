/*
 * Probe (Phase 281): one task moves a window about while another opens and
 * closes a simple refresh window below it and overwrites the memory that gets
 * free.  Whoever repairs the damage must not look at a window that is gone.
 */
#include <exec/types.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <inline/dos.h>
#include "idump.h"
struct Library *IntuitionBase; struct GfxBase *GfxBase;
static volatile LONG stop, running, opened;
static WORD xy[] = { 0, 0, 40, 0, 40, 12, 0, 12, 0, 0 };
static struct Border gb = { 0, 0, 1, 0, JAM1, 5, xy, NULL };
static struct Gadget gad = { NULL, 100, 40, 41, 13, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, (APTR)&gb };
static void other(void)
{
    while (!stop) {
        struct Window *w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 30, WA_Width, 200, WA_Height, 100, WA_Title, (ULONG)"B",
             WA_SimpleRefresh, TRUE, WA_GimmeZeroZero, opened & 1, WA_Activate, FALSE, WA_IDCMP, IDCMP_REFRESHWINDOW, WA_Gadgets, (ULONG)&gad, TAG_END);
        if (w) { opened++; Delay(1 + (opened % 7)); CloseWindow(w); }
        { APTR m[60]; LONG k, j; for (k = 0; k < 60; k++) if ((m[k] = AllocMem(k < 40 ? 160 : 400, MEMF_PUBLIC))) for (j = 0; j < (k < 40 ? 40 : 100); j++) ((ULONG *)m[k])[j] = 0x55555555;
          Delay(2); for (k = 0; k < 60; k++) if (m[k]) FreeMem(m[k], k < 40 ? 160 : 400); }
        Delay(1);
    }
    Forbid(); running = 0;
}
int main(int argc, char **argv)
{
    struct Window *c; LONG i;
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37); GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    c = OpenWindowTags(NULL, WA_Left, 10, WA_Top, 20, WA_Width, 150, WA_Height, 90, WA_Borderless, TRUE, TAG_END);
    if (!c) return 20;
    running = 1;
    CreateNewProcTags(NP_Entry, (ULONG)other, NP_Name, (ULONG)"other", NP_Priority, 2, NP_StackSize, 16384, TAG_DONE);
    for (i = 0; i < 100 || (i < 4000 && opened < 12); i++) { MoveWindow(c, 300, 0); MoveWindow(c, -300, 0); WindowToFront(c); if (i >= 100 && i % 4 == 3) Delay(1); }   /* first as fast as it goes */
    stop = 1; while (running) Delay(2);
    CloseWindow(c);
    probe_s("done"); ps_kv("opened", opened >= 12); probe_ch('\n');
    return 0;
}
