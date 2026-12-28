/*
 * Probe: which messages a slider or scroller sends its program, with and without
 * GA_Immediate and GA_RelVerify, when its knob is dragged and for a click beside
 * it; and that IntuiTicks reach the program while a gadget that has no use for
 * them is held.  How to read a line: gtheld.h.
 */
#include "gtheld.h"

static void drag(const char *label, WORD x, WORD y, WORD dx, WORD dy)
{
    hold(label, x, y);
    to("moved", x + dx, y + dy);
    wait(1);
    release();
}

int main(void)
{
    static STRPTR labels[] = { (STRPTR)"a", (STRPTR)"b", (STRPTR)"c", NULL };
    static const char *const names[] = { "slider", "scroller" };
    static const char *const flags[] = { ": ", ", immediate: ", ", relverify: ", ", immediate, relverify: " };
    struct Gadget *x;
    WORD i, k;

    if (!gt_init())
        return 20;
    for (k = 0; k < 2; k++)
        for (i = 0; i < 4; i++) {
            x = box(16, 100);
            attr = k ? GTSC_Top : GTSL_Level;
            pub = CreateGadget(k ? SCROLLER_KIND : SLIDER_KIND, x, &ng, GTSL_Min, 0, GTSL_Max, 20, GTSL_Level, 10,
                               GTSC_Total, 40, GTSC_Visible, 20, GTSC_Top, 5, PGA_Freedom, LORIENT_VERT,
                               GA_Immediate, i & 1, GA_RelVerify, i >> 1, TAG_END);
            open_win(ALL_IDCMP);
            probe_s("-- ");
            probe_s(names[k]);
            probe_s(flags[i]);
            probe_ch('\n');
            drag("knob", 28, k ? 45 : 70, 0, -10);
            drag("beside", 28, 110, 0, -10);
            close_win();
        }

    P_SECTION("others");
    x = box(80, 40);
    attr = GTPA_Color;
    pub = CreateGadget(PALETTE_KIND, x, &ng, GTPA_Depth, 2, GTPA_Color, 1, TAG_END);
    open_win(ALL_IDCMP);
    drag("palette", 30, 40, 50, 10);
    close_win();
    x = box(16, 40);
    attr = GTMX_Active;
    pub = CreateGadget(MX_KIND, x, &ng, GTMX_Labels, (ULONG)labels, GTMX_Active, 0, GTMX_Spacing, 6, TAG_END);
    open_win(ALL_IDCMP);
    hold("mx", 25, 40);
    wait(2);
    to("moved", 25, 25);
    wait(1);
    release();
    close_win();
    x = box(80, 14);
    attr = GTIN_Number;
    pub = CreateGadget(INTEGER_KIND, x, &ng, GTIN_Number, 42, TAG_END);
    open_win(ALL_IDCMP);
    drag("integer", 30, 26, 20, 0);
    close_win();
    x = box(80, 14);
    attr = GTCY_Active;
    pub = CreateGadget(CYCLE_KIND, x, &ng, GTCY_Labels, (ULONG)labels, TAG_END);
    open_win(ALL_IDCMP);
    drag("cycle", 30, 26, 20, 0);
    close_win();
    x = box(26, 11);
    attr = GTCB_Checked;
    pub = CreateGadget(CHECKBOX_KIND, x, &ng, TAG_END);
    open_win(ALL_IDCMP);
    drag("checkbox", 30, 26, 3, 0);
    close_win();
    no_level = TRUE;
    for (i = 0; i < 2; i++) {
        x = box(80, 14);
        pub = CreateGadget(BUTTON_KIND, x, &ng, GA_Immediate, i, TAG_END);
        attr = GA_Disabled;
        open_win(ALL_IDCMP);
        drag(i ? "button, immediate" : "button", 30, 26, 20, 0);
        drag("released beside it", 30, 26, 100, 50);
        close_win();
    }
    x = box(80, 14);
    open_win(ALL_IDCMP);
    pub = NULL;
    drag("no gadget", 150, 100, 5, 0);
    probe_s("menu button:");
    write_event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON);
    wait(1);
    write_event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE);
    wait(1);
    probe_ch('\n');
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
