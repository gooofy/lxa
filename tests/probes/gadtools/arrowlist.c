/*
 * Probe: the arrows of a listview while they are held: they move the list as
 * those of a scroller do, and the program hears nothing of it.  How to read a
 * line: gtheld.h.
 */
#include "gtheld.h"

static void set(LONG top)
{
    GT_SetGadgetAttrs(pub, win, NULL, GTLV_Top, top, TAG_END);
}

int main(void)
{
    if (!gt_init())
        return 20;
    listview("listview", &items, TAG_IGNORE, 0, ALL_IDCMP);
    hold("more", bx, by);
    wait(7);
    release();
    hold("less", ax, ay);
    wait(6);
    release();
    hold("released beside it", bx, by);
    release_beside();
    hold("out and back", bx, by);
    wait(2);
    to("out", 150, 100);
    wait(5);
    to("back", bx, by);
    wait(2);
    release();
    set(29);
    hold("to the end", bx, by);
    wait(7);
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
    close_win();
    listview("no IDCMP_INTUITICKS", &items, TAG_IGNORE, 0, ALL_IDCMP & ~IDCMP_INTUITICKS);
    hold("more", bx, by);
    wait(6);
    release();
    close_win();
    listview("GetMsg()", &items, TAG_IGNORE, 0, ALL_IDCMP);
    raw = TRUE;
    hold("more", bx, by);
    wait(6);
    release();
    hold("released beside it", bx, by);
    release_beside();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
