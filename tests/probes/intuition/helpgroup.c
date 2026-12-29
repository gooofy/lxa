/*
 * Probe: gadget help (IDCMP_GADGETHELP), continued from intuition/gadgethelp:
 * HelpControl() in a help group, windows that join one later, a window that moves
 * under the pointer, gadgets over each other, a window that does not ask for the
 * messages, and what Intuition's classes answer to GM_HELPTEST.
 */
#include "../helpprobe.h"

/* what the classes of Intuition answer */
static void classes(void)
{
    static const char *const names[] = { "gadgetclass", "buttongclass", "frbuttonclass", "strgclass", "propgclass", "groupgclass" };
    struct gpHitTest ht;
    struct Gadget *o, *m;
    WORD i, k;

    P_SECTION("GM_HELPTEST of the classes, GA_GadgetHelp FALSE and TRUE");
    for (i = 0; i < 6; i++) {
        probe_s(names[i]);
        probe_ch(':');
        for (k = 0; k < 2; k++) {
            o = NewObject(NULL, (STRPTR)names[i], GA_Left, 200, GA_Top, 20, GA_Width, 40, GA_Height, 12, GA_GadgetHelp, k, TAG_END);
            if (!o) {
                probe_s(" no object");
                continue;
            }
            if (i == 5) {
                m = NewObject(cl, NULL, GA_ID, 12, GA_Left, 4, GA_Top, 2, GA_Width, 10, GA_Height, 6, GA_GadgetHelp, k, TAG_END);
                DoMethod((Object *)o, OM_ADDMEMBER, (ULONG)m);
            }
            ht.MethodID = GM_HELPTEST;
            ht.gpht_Mouse.X = 5;
            ht.gpht_Mouse.Y = 4;
            probe_ch(' ');
            probe_hex(DoGadgetMethodA(o, w, NULL, (Msg)&ht), 8);
            ht.gpht_Mouse.X = 30;
            probe_ch('/');
            probe_hex(DoGadgetMethodA(o, w, NULL, (Msg)&ht), 8);
            DisposeObject(o);
        }
        probe_ch('\n');
    }
    tests = 0;
}

static struct Window *late(ULONG tag, ULONG value)
{
    return OpenWindowTags(NULL, WA_Left, 450, WA_Top, 12, WA_Width, 80, WA_Height, 100, WA_IDCMP, IDCMP_GADGETHELP,
                          tag, value, TAG_END);
}

/* who is in a group, and has help on, when a window opens later */
static void join(const char *label, ULONG tag, ULONG value)
{
    struct Window *n = late(tag, value), *old = b;

    if (!n)
        return;
    P_SECTION(label);
    b = n;
    to("inside A", 260, 60);
    to("inside the new one", 440, 60);
    to("inside A", 260, 60);
    b = old;
    CloseWindow(n);
    said("closed");
}

int main(void)
{
    struct Message *m;

    if (!help_init())
        return 20;
    ActivateWindow(w);
    HelpControl(w, HC_GADGETHELP);
    go(12, 75);
    Delay(8);
    go(260, 60);
    Delay(8);
    while ((m = GetMsg(w->UserPort)))
        ReplyMsg(m);
    said("inside A");

    P_SECTION("on in B only");
    HelpControl(w, 0);
    said("HelpControl(A, 0)");
    to("gadget that answers", 14, 75);
    HelpControl(b, HC_GADGETHELP);
    said("HelpControl(B)");
    to("inside A", 260, 60);
    to("gadget that answers", 14, 75);
    HelpControl(b, 0);
    said("HelpControl(B, 0)");
    to("inside A", 260, 60);
    HelpControl(c, HC_GADGETHELP);
    ActivateWindow(c);
    said("C, on and active");
    to("inside C", 60, 130);
    to("inside A", 260, 60);
    to("no window", 420, 130);

    P_SECTION("nothing moves but the window");
    HelpControl(w, HC_GADGETHELP);
    ActivateWindow(w);
    to("gadget that answers", 12, 75);
    MoveWindow(w, 40, 0);
    said("window moved");
    to("one pixel on", 13, 75);
    MoveWindow(w, -40, 0);
    said("moved back");
    to("one pixel on", 12, 75);
    RemoveGList(w, hit, 1);
    said("gadget removed");
    to("one pixel on", 13, 75);
    AddGList(w, hit, -1, 1, NULL);
    said("added");
    to("one pixel on", 12, 75);

    P_SECTION("gone and back before Intuition looks");
    to("inside A", 260, 60);
    to("gadget that answers", 12, 75);
    RemoveGList(w, hit, 1);
    AddGList(w, hit, -1, 1, NULL);
    to("one pixel on", 13, 75);
    RemoveGList(w, hit, 1);
    AddGList(w, hit, -1, 1, NULL);
    HelpControl(w, HC_GADGETHELP);
    said("HelpControl()");
    RemoveGList(w, hit, 1);
    hit = make(31, 10, TRUE);
    AddGList(w, hit, -1, 1, NULL);
    to("another object", 12, 75);
    to("gadget that answers", 12, 75);

    P_SECTION("one over the other");
    RemoveGList(w, none, 1);
    none->LeftEdge = 5;
    none->Width = 80;
    AddGList(w, none, 0, 1, NULL);
    to("both, the first says no", 14, 75);
    to("only that one", 6, 75);
    RemoveGList(w, unasked, 1);
    unasked->LeftEdge = 50;
    AddGList(w, unasked, 0, 1, NULL);
    to("both, the first does not know help", 55, 75);
    RemoveGList(w, unasked, 1);
    unasked->LeftEdge = 130;
    AddGList(w, unasked, -1, 1, NULL);

    P_SECTION("without IDCMP_GADGETHELP");
    ModifyIDCMP(b, IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW);
    to("inside B", 340, 60);
    to("no window", 420, 130);
    to("inside B", 340, 60);
    ModifyIDCMP(b, IDCMP_GADGETHELP | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW);
    to("asked for, one pixel on", 341, 60);
    to("inside A", 260, 60);

    join("a window that opens in the group", WA_HelpGroup, 4711);
    join("by its window", WA_HelpGroupWindow, (ULONG)w);
    join("in no group", TAG_IGNORE, 0);
    join("in group 0", WA_HelpGroup, 0);
    HelpControl(c, HC_GADGETHELP);
    ActivateWindow(c);
    to("C is in none", 60, 130);
    join("by a window without a group", WA_HelpGroupWindow, (ULONG)c);
    ActivateWindow(w);
    classes();
    help_exit();
    return 0;
}
