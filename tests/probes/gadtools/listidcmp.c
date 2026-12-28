/*
 * Probe: a line of a listview is held as in listheld, in windows with other
 * message classes, and in a program that uses GetMsg().  How to read a line:
 * gtheld.h.
 */
#include "listdrag.h"

static void drags(const char *name, ULONG idcmp)
{
    listview(name, &items, GTLV_ShowSelected, 0, idcmp);
    over_lines();
    below();
    close_win();
}

int main(void)
{
    if (!gt_init())
        return 20;
    drags("no IDCMP_MOUSEMOVE", ALL_IDCMP & ~IDCMP_MOUSEMOVE);
    drags("no IDCMP_INTUITICKS", ALL_IDCMP & ~IDCMP_INTUITICKS);
    drags("no IDCMP_GADGETDOWN", ALL_IDCMP & ~IDCMP_GADGETDOWN);
    drags("no IDCMP_MOUSEBUTTONS", ALL_IDCMP & ~IDCMP_MOUSEBUTTONS);     /* scrolls on for ever */
    drags("IDCMP_DELTAMOVE", ALL_IDCMP | IDCMP_DELTAMOVE);
    listview("WFLG_REPORTMOUSE", &items, GTLV_ShowSelected, 0, ALL_IDCMP);
    ReportMouse(TRUE, win);
    over_lines();
    below();
    close_win();
    listview("GetMsg()", &items, GTLV_ShowSelected, 0, ALL_IDCMP);
    raw = TRUE;
    over_lines();
    below();
    above();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
