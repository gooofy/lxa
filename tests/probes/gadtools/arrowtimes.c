/*
 * Probe: when the arrow of a scroller repeats: the pointer leaves it and comes
 * back, the level reaches its end or is set by the program, the menu button is
 * pressed, the program answers late.  How to read a line: gtheld.h.
 */
#include "gtheld.h"

static void set(LONG top)
{
    GT_SetGadgetAttrs(pub, win, NULL, GTSC_Top, top, TAG_END);
}

int main(void)
{
    if (!gt_init())
        return 20;
    scroller("immediate, relverify", TRUE, TRUE, TRUE, ALL_IDCMP);
    hold("out and back", bx, by);
    wait(2);
    to("out", 150, 100);
    wait(5);
    to("back", bx, by);
    wait(2);
    to("out", 150, 100);
    wait(1);
    to("back", bx, by);
    wait(1);
    release();
    set(34);
    hold("to the end", bx, by);
    wait(7);
    release();
    hold("again", bx, by);
    wait(5);
    release();
    set(1);
    hold("to the start", ax, ay);
    wait(6);
    release();
    hold("set by the program", bx, by);
    wait(5);
    set(20);
    wait(2);
    release();
    hold("menu button", bx, by);
    wait(5);
    write_event(IECLASS_RAWMOUSE, IECODE_RBUTTON,
                IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON);
    wait(2);
    release();
    write_event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE);
    late = 2;
    hold("each answered 2 ticks later", bx, by);
    wait(13);
    release();
    late = -1;
    hold("no answer for 7", bx, by);
    wait(7);
    late = 0;
    wait(5);
    release();
    hold("no answer until after the release", bx, by);
    late = -1;
    wait(7);
    button(FALSE);
    late = 0;
    ended();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
