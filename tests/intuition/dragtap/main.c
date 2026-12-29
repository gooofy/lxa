/*
 * A window that the user drags with the host's mouse further than it can go
 * (test DragTest.HandlersSeeTheMouse): prints where an input handler ahead of
 * Intuition saw the mouse last while the button was held, and where the window
 * was then and is afterwards.
 */
#include "../../probes/intuition/menusess.h"

static volatile WORD g_x, g_y, g_left, g_top;
static volatile BOOL g_up;

/* a0 = event list */
__attribute__((used)) struct InputEvent *tap_c(struct InputEvent *events)
{
    struct InputEvent *ie;

    for (ie = events; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_POINTERPOS) {
            g_x = ie->ie_X;
            g_y = ie->ie_Y;
        } else if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX)) {
            g_left = g_a->LeftEdge;
            g_top = g_a->TopEdge;
            g_up = TRUE;
        }
    return events;
}

void tap(void);
__asm__("    .text\n    .even\n    .globl _tap\n_tap:\n    move.l %a0,-(%sp)\n    jsr _tap_c\n    addq.l #4,%sp\n    rts\n");

int main(void)
{
    static struct Interrupt is;

    if (!setup())
        return 20;
    is.is_Node.ln_Type = NT_INTERRUPT;
    is.is_Node.ln_Pri = 51;
    is.is_Code = (void (*)())tap;
    g_req[0]->io_Command = IND_ADDHANDLER;
    g_req[0]->io_Data = &is;
    DoIO((struct IORequest *)g_req[0]);
    printf("READY %d,%d\n", g_a->LeftEdge, g_a->TopEdge);
    while (!g_up)
        Delay(1);
    Delay(5);
    g_req[0]->io_Command = IND_REMHANDLER;
    g_req[0]->io_Data = &is;
    DoIO((struct IORequest *)g_req[0]);
    printf("mouse %d,%d window %d,%d then %d,%d pointer %d,%d\n", g_x, g_y, g_left, g_top, g_a->LeftEdge,
           g_a->TopEdge, g_s->MouseX, g_s->MouseY);
    cleanup();
    return 0;
}
