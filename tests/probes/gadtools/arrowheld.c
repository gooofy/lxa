/*
 * Probe: the arrows of a scroller, with and without GA_Immediate and
 * GA_RelVerify, while they are held.  How to read a line: gtheld.h.
 */
#include "gtheld.h"

static void more_and_less(void)
{
    hold("more", bx, by);
    wait(7);
    release();
    hold("less", ax, ay);
    wait(6);
    release();
    hold("released beside it", bx, by);
    release_beside();
}

int main(void)
{
    if (!gt_init())
        return 20;
    scroller("vertical, immediate, relverify", TRUE, TRUE, TRUE, ALL_IDCMP);
    more_and_less();
    close_win();
    scroller("horizontal, immediate", FALSE, TRUE, FALSE, ALL_IDCMP);
    more_and_less();
    close_win();
    scroller("horizontal, relverify", FALSE, FALSE, TRUE, ALL_IDCMP);
    more_and_less();
    close_win();
    scroller("vertical", TRUE, FALSE, FALSE, ALL_IDCMP);
    more_and_less();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
