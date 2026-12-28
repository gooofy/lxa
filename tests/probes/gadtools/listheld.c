/*
 * Probe: the user presses the select button on a line of a listview and moves the
 * pointer: the selected line follows it, and the list scrolls while the pointer
 * is above or below it.  How to read a line: gtheld.h.
 */
#include "listdrag.h"

int main(void)
{
    if (!gt_init())
        return 20;
    listview("GTLV_ShowSelected, NULL", &items, GTLV_ShowSelected, 0, ALL_IDCMP);
    hold("a click", 50, LINE(2));
    release();
    over_lines();
    below();
    above();
    hold("out, farther and back", 50, LINE(7));
    to("out", 50, 105);
    wait(2);
    to("farther", 50, 125);
    wait(2);
    to("line 2", 50, LINE(2));
    wait(1);
    to("out", 50, 105);
    wait(1);
    release();
    hold("to the right", 50, LINE(2));
    wait(1);
    to("line 5", 150, LINE(5));
    wait(1);
    to("on an arrow", 112, 95);
    wait(2);
    release();
    hold("the first and last rows", 50, LINE(4));
    wait(1);
    to("22", 50, 22);
    wait(1);
    to("21", 50, 21);
    wait(1);
    to("93", 50, 93);
    wait(1);
    to("94", 50, 94);
    wait(1);
    release();
    GT_SetGadgetAttrs(pub, win, NULL, GTLV_Top, 30, TAG_END);
    hold("the end", 50, LINE(7));
    to("out", 50, 105);
    wait(3);
    release();
    hold("another line set", 50, LINE(1));
    wait(1);
    GT_SetGadgetAttrs(pub, win, NULL, GTLV_Selected, 35, TAG_END);
    listen();
    wait(1);
    release();
    hold("labels taken away", 50, LINE(1));
    wait(1);
    GT_SetGadgetAttrs(pub, win, NULL, GTLV_Labels, ~0, TAG_END);
    to("out", 50, 12);
    wait(2);
    GT_SetGadgetAttrs(pub, win, NULL, GTLV_Labels, (ULONG)&items, TAG_END);
    probe_s(" given back");
    wait(2);
    release();
    hold("answered after the release", 50, LINE(1));
    late = -1;
    wait(1);
    button(FALSE);
    wait(1);
    point(50, LINE(6));
    wait(1);
    late = 0;
    ended();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
