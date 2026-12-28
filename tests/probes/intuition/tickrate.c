/*
 * Probe: when IntuiTicks come.  input.device sends an IECLASS_TIMER event
 * through its handlers every 6 frames (a timer request of 0.1 s in UNIT_VBLANK,
 * made anew when the handlers are done with the event before); Intuition, one of
 * the handlers, makes an IDCMP_INTUITICKS message for the active window from
 * each that reaches it, if the window has answered the one before.  How to read
 * a line: tickprobe.h.  What the user does meanwhile: intuition/tickheld.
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

int main(void)
{
    static const WORD lates[] = { 2, 4, 8, 14 };
    static char label[] = "answered after ..";
    BOOL plain = TRUE, exact = TRUE;
    WORD i;

    if (!tick_init())
        return 20;

    go(180, 60);
    begin();
    pass(46, 0);
    show("answered at once", 7);
    for (i = 1; i < nev; i++) {
        plain &= ev[i].plain;
        exact &= apart(i) > 118000 && apart(i) < 122000;
    }
    P_BOOL("the events' times are 120 ms apart", exact);
    P_BOOL("they have no code and no position", plain);
    P_LONG("their qualifier", ev[1].qual);

    for (i = 0; i < 4; i++) {
        label[15] = lates[i] < 10 ? ' ' : '1';
        label[16] = '0' + lates[i] % 10;
        begin();
        pass(40, lates[i]);
        show(label, 6);
    }
    begin();
    pass(29, -1);
    pass(20, 0);
    show("answered after the fifth", 8);

    begin();
    ActivateWindow(b);
    pass(18, 0);
    ActivateWindow(w);
    pass(18, 0);
    show("the other window active, back after three", 6);
    ModifyIDCMP(b, IDCMP_CLOSEWINDOW);
    begin();
    ActivateWindow(b);
    pass(18, 0);
    ActivateWindow(w);
    pass(18, 0);
    show("the same, it wants no ticks", 6);
    ModifyIDCMP(b, TICKS);

    /* who makes the ticks */
    begin();
    swallow = 3;
    pass(38, 0);
    show("a handler takes three events", 6);
    begin();
    write_event(IECLASS_TIMER, 0, 0);
    pass(12, 0);
    write_event(IECLASS_TIMER, 0, 0);
    pass(14, 0);
    show("two events written", 6);

    /* from when the 6 frames count */
    for (i = 2; i < 9; i += 3) {
        begin();
        busy = i;
        pass(46, 0);
        busy = 0;
        probe_s("a handler takes ");
        probe_dec(i);
        show(" frames for each", 3);
    }
    begin();
    Forbid();
    burn(7);
    Permit();
    pass(20, 0);
    show("9 frames without multitasking", 3);
    tick_exit();
    return 0;
}
