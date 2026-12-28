/*
 * Probe: IntuiTicks and what the user does.  The timer events and the ticks keep
 * their pace while keys come, the pointer moves, a button is held, a gadget is
 * active, a menu is open or a requester covers the window; an active gadget of a
 * class of its own gets each timer event with GM_HANDLEINPUT, and the window its
 * tick.  How to read a line: tickprobe.h.
 */
#include "tickprobe.h"

static void write_event(UBYTE class, UWORD code, UWORD qual)
{
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static void held(const char *label, WORD x, WORD y, UWORD button)
{
    go(x, y);
    begin();
    press(button, TRUE);
    pass(34, 0);
    show(label, 5);
    press(button, FALSE);
}

int main(void)
{
    static struct Requester rq;
    WORD i;

    if (!tick_init())
        return 20;

    begin();
    for (i = 0; i < 9; i++) {
        write_event(IECLASS_RAWKEY, 0x20, 0);
        pass(2, 0);
        write_event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0);
        pass(2, 0);
    }
    show("a key every 4 frames", 5);
    begin();
    for (i = 0; i < 12; i++) {
        go(180 + i, 60);
        pass(1, 0);
    }
    show("the pointer moves", 5);
    held("select button held", 180, 60, IECODE_LBUTTON);
    held("boolean gadget held", 70, 46, IECODE_LBUTTON);
    held("knob held", 70, 66, IECODE_LBUTTON);
    held("menu button held", 180, 60, IECODE_RBUTTON);
    Forbid();
    w->Flags |= WFLG_RMBTRAP;
    Permit();
    held("menu button held, WFLG_RMBTRAP", 180, 60, IECODE_RBUTTON);
    held("string gadget active", 70, 26, IECODE_LBUTTON);
    held("custom gadget active", 70, 86, IECODE_LBUTTON);
    key(0x45);
    memset(&rq, 0, sizeof(rq));
    rq.LeftEdge = rq.TopEdge = 20;
    rq.Width = 60;
    rq.Height = 30;
    begin();
    Request(&rq, w);
    pass(32, 0);
    EndRequest(&rq, w);
    show("requester in the window", 5);
    tick_exit();
    return 0;
}
