/*
 * Probe: a line of a listview is held as in listheld, in a GimmeZeroZero window.
 * How to read a line: gtheld.h.
 */
#include "listdrag.h"

int main(void)
{
    struct Gadget *x;
    WORD top;

    if (!gt_init())
        return 20;
    P_SECTION("WFLG_GIMMEZEROZERO");
    x = box(100, 80);
    pub = CreateGadget(LISTVIEW_KIND, x, &ng, GTLV_Labels, (ULONG)&items, GTLV_Top, 5, GTLV_ShowSelected, 0,
                       TAG_END);
    win = OpenWindowTags(NULL, WA_Left, 300, WA_Top, 20, WA_Width, 200, WA_Height, 130, WA_Activate, TRUE,
                         WA_Title, (ULONG)"GadTools", WA_GimmeZeroZero, TRUE, WA_Gadgets, (ULONG)list,
                         WA_IDCMP, ALL_IDCMP, TAG_END);
    GT_RefreshWindow(win, NULL);
    top = win->BorderTop;
    last_top = last_line = -2;
    lines = TRUE;
    attr = GTLV_Selected;
    hold("a click", 50, LINE(2) + top);
    wait(1);
    to("line 4", 50, LINE(4) + top);
    wait(1);
    release();
    hold("above", 50, LINE(2) + top);
    wait(1);
    to("out", 50, 15 + top);
    wait(2);
    release();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
