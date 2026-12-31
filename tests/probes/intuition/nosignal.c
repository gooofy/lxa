/*
 * OpenWindow() for a window that needs a message port when the task has no signal
 * left for it: there is no window, and nothing of it stays, neither memory nor a
 * layer nor an open font.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <graphics/layers.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/graphics.h>
#include <inline/intuition.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;

static LONG layers(const struct Screen *s)
{
    const struct Layer *l;
    LONG n = 0;

    for (l = s->LayerInfo.top_layer; l; l = l->back)
        n++;
    return n;
}

int main(void)
{
    struct NewScreen ns = { 0, 0, 640, 100, 2, 0, 1, HIRES, CUSTOMSCREEN | SCREENBEHIND };
    struct NewWindow nw = { 20, 20, 200, 60, 0, 1, IDCMP_CLOSEWINDOW, WFLG_CLOSEGADGET | WFLG_DRAGBAR, NULL, NULL,
                            (UBYTE *)"W", NULL, NULL, 0, 0, 0, 0, CUSTOMSCREEN };
    static const char *const kinds[] = { "plain", "gimmezerozero", "without IDCMP" };
    struct Screen *s = OpenScreen(&ns);
    struct TextFont *font = s->RastPort.Font;
    ULONG taken = 0;
    WORD i, turn;
    BYTE bit;

    nw.Screen = s;
    while ((bit = AllocSignal(-1)) >= 0)
        taken |= 1UL << bit;
    for (i = 0; i < 3; i++) {
        LONG layers_before = layers(s), used = font->tf_Accessors;
        ULONG free = 0;
        BOOL open = FALSE;

        if (i == 1)
            nw.Flags |= WFLG_GIMMEZEROZERO;
        if (i == 2)
            nw.IDCMPFlags = 0;
        for (turn = 0; turn < 3; turn++) {              /* the first may leave something for the next */
            struct Window *w = OpenWindow(&nw);

            if (w) {
                open = TRUE;
                CloseWindow(w);
            }
            Delay(5);
            if (!turn)
                free = AvailMem(MEMF_ANY);
        }
        Printf((STRPTR)"%s: %s, layers %ld, font %ld, memory %ld\n", (LONG)kinds[i], (LONG)(open ? "open" : "no window"),
               layers(s) - layers_before, font->tf_Accessors - used, free - AvailMem(MEMF_ANY));
    }
    for (bit = 0; bit < 32; bit++)
        if (taken & 1UL << bit)
            FreeSignal(bit);
    CloseScreen(s);
    return 0;
}
