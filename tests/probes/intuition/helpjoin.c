/*
 * Probe (Task S12f): gadget help in windows that open later: one that joins a
 * help group has help on if the group has, one without any gadget is told
 * nothing, and with another window active what was told before counts no more.
 */
#include "../helpprobe.h"

int main(void)
{
    static const char *const kinds[] = { "no gadgets", "a close gadget", "a drag bar" };
    struct Window *old;
    WORD i;

    if (!help_init())
        return 20;
    old = b;
    ActivateWindow(w);
    HelpControl(w, HC_GADGETHELP);
    Delay(10);
    to("inside A", 260, 60);
    to("inside B", 340, 60);
    for (i = 0; i < 7; i++) {
        P_SECTION(i == 6 ? "joined, a close gadget, no HelpControl()" : i & 1 ? "joined" : "in no group");
        if (i < 6)
            P_STR("with", kinds[i >> 1]);
        b = OpenWindowTags(NULL, WA_Left, 460, WA_Top, 12, WA_Width, 80, WA_Height, 100,
                           WA_IDCMP, IDCMP_GADGETHELP | IDCMP_ACTIVEWINDOW,
                           WA_Flags, i == 6 || i >> 1 == 1 ? WFLG_CLOSEGADGET : i >> 1 ? WFLG_DRAGBAR : 0,
                           i == 6 || (i & 1) ? WA_HelpGroup : TAG_IGNORE, 4711, TAG_END);
        if (!b)
            break;
        if (i < 6)
            HelpControl(b, HC_GADGETHELP);
        to("in it", 440, 60);
        to("in A", 260, 60);
        ActivateWindow(b);
        said("it is active");
        to("in it", 440, 60);
        to("in it, further", 441, 61);
        to("in A", 260, 60);
        ActivateWindow(w);
        said("A is active");
        to("in it", 440, 60);
        to("in A", 260, 60);
        CloseWindow(b);
    }
    b = old;
    help_exit();
    return 0;
}
