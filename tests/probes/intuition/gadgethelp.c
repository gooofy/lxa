/*
 * Probe: gadget help (IDCMP_GADGETHELP): which gadgets of the program and of the
 * system answer, with what code and to which window, when the pointer enters,
 * moves inside and leaves them, with another window active and while a button is
 * held.  AmigaWriter shows its help bubbles so.
 */
#include "../helpprobe.h"

static void tour(void)
{
    to("inside A", 260, 60);
    to("inside A again", 262, 61);
    to("gadget that answers", 12, 75);
    to("further in it", 20, 76);
    to("gadget with a code", 52, 75);
    to("further in it", 60, 75);
    to("gadget that says no", 92, 75);
    to("gadget without GA_GadgetHelp", 132, 75);
    to("disabled gadget", 172, 75);
    to("plain gadget with help", 12, 90);
    to("plain gadget without", 52, 90);
    to("title bar", 120, 4);
    to("depth gadget", 290, 4);
    to("close gadget", 6, 4);
    to("size gadget", 292, 95);
    to("border", 100, 98);
    to("inside B", 340, 60);
    to("inside C", 60, 130);
    to("no window", 420, 130);
    to("inside A", 260, 60);
}

int main(void)
{
    if (!help_init())
        return 20;
    P_SECTION("help off");
    to("inside A", 260, 60);
    ActivateWindow(w);
    said("A active");
    to("gadget that answers", 12, 75);

    P_SECTION("help on");
    HelpControl(w, HC_GADGETHELP);
    said("HelpControl(A)");
    tour();

    P_SECTION("another window active");
    ActivateWindow(b);
    said("B active");
    to("gadget that answers", 12, 75);
    to("inside B", 340, 60);
    ActivateWindow(c);
    said("C active");
    to("gadget that answers", 12, 75);
    to("inside B", 340, 60);
    to("inside C", 60, 130);
    ActivateWindow(w);
    said("A active");

    P_SECTION("button held");
    to("gadget that answers", 12, 75);
    down();
    said("down");
    to("in the next gadget", 52, 75);
    up();
    said("up");
    to("further in it", 54, 75);
    to("inside A", 260, 60);
    down();
    said("down");
    to("gadget that answers", 12, 75);
    up();
    said("up");

    plain(&str, 23, 100, GFLG_EXTENDED, GMORE_GADGETHELP);
    str.GadgetType = GTYP_STRGADGET;
    str.SpecialInfo = (APTR)&si;
    AddGList(w, (struct Gadget *)&str, -1, 1, NULL);
    ActivateGadget((struct Gadget *)&str, w, NULL);
    to("a string gadget is active, in it", 105, 90);
    to("gadget that answers", 12, 75);
    to("inside A", 260, 60);
    to("plain gadget with help", 12, 90);
    down();
    said("down");
    to("gadget with a code", 52, 75);
    up();
    said("up");
    to("title bar", 120, 4);
    down();
    said("down");
    up();
    said("up");
    to("inside A", 260, 60);
    press(IECODE_RBUTTON, TRUE);
    said("menu button down");
    to("gadget that answers", 12, 75);
    press(IECODE_RBUTTON, FALSE);
    said("menu button up");
    to("inside A", 260, 60);
    RemoveGList(w, (struct Gadget *)&str, 1);

    help_exit();
    return 0;
}
