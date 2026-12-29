/*
 * Test: devices/mouse_hardware
 *
 * Programs that poll the mouse buttons in the hardware (left: bit 6 of
 * $BFE001, right and middle: bits 10 and 8 of $DFF016, 0 while pressed) see
 * them exactly as long as Intuition's messages say.  The scenario
 * tests/scenarios/interactive/mouse_hardware.yaml holds the left and then the
 * right button; a key or the window's close gadget ends the program.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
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
struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

#define HELD_LEFT   1
#define HELD_RIGHT  2
#define HELD_MIDDLE 4
#define MAX_CHANGES 32

static volatile UBYTE *volatile g_pra = (volatile UBYTE *)0xbfe001;
static volatile UWORD *volatile g_potinp = (volatile UWORD *)0xdff016;

static UWORD held_now(void)
{
    UWORD pot = *g_potinp;

    return (*g_pra & 0x40 ? 0 : HELD_LEFT) | (pot & 0x400 ? 0 : HELD_RIGHT) | (pot & 0x100 ? 0 : HELD_MIDDLE);
}

int main(void)
{
    static UWORD states[MAX_CHANGES], codes[MAX_CHANGES];
    static WORD xs[MAX_CHANGES], ys[MAX_CHANGES];
    LONG nstates = 0, ncodes = 0, i;
    UWORD last;
    struct Window *win;
    struct IntuiMessage *msg;
    BOOL done = FALSE;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    win = OpenWindowTags(NULL,
                         WA_Left, 40, WA_Top, 40, WA_Width, 240, WA_Height, 80,
                         WA_Title, (ULONG)"Mouse Hardware",
                         WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY,
                         WA_Flags, WFLG_ACTIVATE | WFLG_RMBTRAP | WFLG_CLOSEGADGET,
                         TAG_DONE);
    if (!win)
        return 20;

    last = held_now();
    Printf((STRPTR)"held at the start: %ld\n", (LONG)last);
    Printf((STRPTR)"Ready\n");
    Flush(Output());

    while (!done) {
        UWORD now;

        WaitTOF();
        now = held_now();
        if (now != last && nstates < MAX_CHANGES)
            states[nstates++] = now;
        last = now;
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)) != NULL) {
            if (msg->Class != IDCMP_MOUSEBUTTONS)
                done = TRUE;
            else if (ncodes < MAX_CHANGES) {
                xs[ncodes] = msg->MouseX;
                ys[ncodes] = msg->MouseY;
                codes[ncodes++] = msg->Code;
            }
            ReplyMsg((struct Message *)msg);
        }
    }

    for (i = 0; i < nstates; i++)
        Printf((STRPTR)"hardware: left %ld right %ld middle %ld\n", (LONG)(states[i] & HELD_LEFT ? 1 : 0),
               (LONG)(states[i] & HELD_RIGHT ? 1 : 0), (LONG)(states[i] & HELD_MIDDLE ? 1 : 0));
    for (i = 0; i < ncodes; i++)
        Printf((STRPTR)"message: code 0x%02lx at %ld,%ld\n", (LONG)codes[i], (LONG)xs[i], (LONG)ys[i]);

    CloseWindow(win);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
