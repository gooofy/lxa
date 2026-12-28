/*
 * Probe: a line of a listview is held as in listheld, with other values of
 * GTLV_ShowSelected, with GTLV_ReadOnly, and in lists that have few lines or
 * none.  How to read a line: gtheld.h.
 */
#include "listdrag.h"

int main(void)
{
    static struct List few, none;
    static struct Node fewnodes[4];
    struct Gadget *x;
    WORD i;

    if (!gt_init())
        return 20;
    NewList(&few);
    NewList(&none);
    for (i = 0; i < 4; i++) {
        fewnodes[i].ln_Name = numbers[i];
        AddTail(&few, &fewnodes[i]);
    }

    listview("no GTLV_ShowSelected", &items, GTLV_Selected, 7, ALL_IDCMP);
    show_lines();
    probe_ch('\n');
    over_lines();
    below();
    close_win();

    P_SECTION("GTLV_ShowSelected, a string gadget");
    x = box(100, 14);
    shown_in = x = CreateGadget(STRING_KIND, x, &ng, GTST_MaxChars, 16, TAG_END);
    ng.ng_Height = 90;
    pub = CreateGadget(LISTVIEW_KIND, x, &ng, GTLV_Labels, (ULONG)&items, GTLV_Top, 5,
                       GTLV_ShowSelected, (ULONG)shown_in, TAG_END);
    open_win(ALL_IDCMP);
    over_lines();
    below();
    above();
    GT_SetGadgetAttrs(pub, win, NULL, GTLV_Selected, 9, TAG_END);
    listen();
    probe_ch('\n');
    close_win();

    listview("GTLV_ReadOnly", &items, GTLV_ReadOnly, TRUE, ALL_IDCMP);
    over_lines();
    below();
    close_win();
    listview("four lines", &few, GTLV_ShowSelected, 0, ALL_IDCMP);
    over_lines();
    below();
    above();
    close_win();
    listview("an empty list", &none, GTLV_ShowSelected, 0, ALL_IDCMP);
    below();
    close_win();
    listview("no list", NULL, GTLV_ShowSelected, 0, ALL_IDCMP);
    below();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
