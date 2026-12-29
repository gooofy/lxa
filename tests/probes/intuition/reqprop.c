/*
 * Probe: proportional gadgets in a requester: the knob held and moved, a click into the
 * container, both with and without GACT_FOLLOWMOUSE, and ModifyProp(),
 * NewModifyProp(), OnGadget(), OffGadget() and RefreshGList() with the requester given.
 */
#include "reqgad.h"

static struct PropInfo g_pi;
static struct Image g_im;
static struct Gadget g_pg = { NULL, 10, 10, 100, 12, 0, 0, GTYP_REQGADGET | GTYP_PROPGADGET, &g_im, NULL, NULL, 0, &g_pi, 4, NULL };
static struct Gadget g_bg = { &g_pg, 10, 35, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 5, NULL };

/* where the knob is on the screen: pen 1 in the middle row */
static void state(const char *what)
{
    WORD x, a = -1, b = -1;

    told(what);
    WaitBlit();
    for (x = 3; x < 97; x++)
        if (ReadPixel(&g_s->RastPort, 40 + 30 + 10 + x, 40 + 30 + 10 + 6) != 0) {
            if (a < 0)
                a = x;
            b = x;
        }
    printf("    pot %x selected %d knobhit %d image %d,%d knob %d-%d\n", g_pi.HorizPot, (g_pg.Flags & GFLG_SELECTED) != 0,
           (g_pi.Flags & KNOBHIT) != 0, g_im.LeftEdge, g_im.Width, a, b);
}

static void one(const char *what, UWORD act)
{
    printf("%s\n", what);
    memset(&g_pi, 0, sizeof(g_pi));
    g_pi.Flags = AUTOKNOB | FREEHORIZ;
    g_pi.HorizBody = 0x4000;
    g_pg.Activation = act;
    to(200, 130);
    Request(requester(&g_rq, 30, 30, 120, 60, &g_bg, 0), g_a);
    quiet();
    state("shown");
    to(30 + 10 + 12, 30 + 16);
    button(IECODE_LBUTTON);
    state("press on the knob");
    to(30 + 10 + 40, 30 + 16);
    state("moved");
    to(30 + 10 + 60, 30 + 80);
    state("moved, below the requester");
    button(LUP);
    state("release");
    to(30 + 10 + 10, 30 + 16);
    button(IECODE_LBUTTON);
    state("press beside the knob");
    button(LUP);
    state("release");
    if (act == GACT_RELVERIFY) {
        ModifyProp(&g_pg, g_a, &g_rq, AUTOKNOB | FREEHORIZ, 0xffff, 0, 0x8000, 0);
        state("ModifyProp()");
        NewModifyProp(&g_pg, g_a, &g_rq, AUTOKNOB | FREEHORIZ, 0, 0, 0x2000, 0, 1);
        state("NewModifyProp()");
        printf("  without the requester\n");
        NewModifyProp(&g_pg, g_a, NULL, AUTOKNOB | FREEHORIZ, 0x8000, 0, 0x2000, 0, 1);
        state("NewModifyProp()");
        RefreshGList(&g_pg, g_a, &g_rq, 1);
        state("RefreshGList() with it");
        OffGadget(&g_bg, g_a, &g_rq);
        printf("  OffGadget() %08lx\n", shown(70, 70, 120, 60));
        to(30 + 20, 30 + 40);
        button(IECODE_LBUTTON);
        button(LUP);
        state("click");
        OnGadget(&g_bg, g_a, &g_rq);
        printf("  OnGadget() %08lx\n", shown(70, 70, 120, 60));
        button(IECODE_LBUTTON);
        button(LUP);
        state("click");
    }
    EndRequest(&g_rq, g_a);
    state("end");
    if (!finish_events())
        printf("input hangs\n");
}

int main(void)
{
    if (!rg_begin())
        return 20;
    one("RELVERIFY", GACT_RELVERIFY);
    one("RELVERIFY IMMEDIATE", GACT_RELVERIFY | GACT_IMMEDIATE);
    one("RELVERIFY IMMEDIATE FOLLOWMOUSE", GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE);
    one("nothing", 0);
    one("ENDGADGET RELVERIFY", GACT_ENDGADGET | GACT_RELVERIFY);
    rg_end();
    return 0;
}
