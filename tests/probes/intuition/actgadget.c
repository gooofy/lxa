/*
 * Probe (Phase 281): ActivateGadget() on a string gadget while the user holds
 * something with the mouse; on a GadTools palette and a custom gadget, and what
 * ends those: another window, RemoveGList(), CloseWindow(), a click.
 */
#include "holdprobe.h"

static struct Gadget *gt, *pal;
static APTR vi;

static void palette(void)
{
    struct NewGadget ng;

    gt = NULL;
    vi = GetVisualInfoA(w->WScreen, NULL);
    pal = CreateContext(&gt);
    memset(&ng, 0, sizeof(ng));
    ng.ng_LeftEdge = 130;
    ng.ng_TopEdge = 20;
    ng.ng_Width = 80;
    ng.ng_Height = 40;
    ng.ng_VisualInfo = vi;
    pal = CreateGadget(PALETTE_KIND, pal, &ng, GTPA_Depth, 2, TAG_END);
    AddGList(w, gt, -1, -1, NULL);
    RefreshGList(gt, w, NULL, -1);
    GT_RefreshWindow(w, NULL);
}

/* a gadget that stays active until a button is released or pressed elsewhere */
static struct Gadget custom;
static struct Hook hook;

static ULONG hookfunc(register struct Hook *h __asm("a0"), register struct Gadget *obj __asm("a2"),
                      register Msg msg __asm("a1"))
{
    struct gpInput *gpi = (struct gpInput *)msg;

    switch (msg->MethodID) {
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
        probe_s(gpi->gpi_IEvent ? " [goactive event]" : " [goactive]");
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT:
        if (gpi->gpi_IEvent->ie_Class == IECLASS_RAWMOUSE) {
            if (gpi->gpi_IEvent->ie_Code == SELECTUP)
                return GMR_NOREUSE | GMR_VERIFY;
            if (gpi->gpi_IEvent->ie_Code == SELECTDOWN)
                return GMR_REUSE;
        }
        return GMR_MEACTIVE;
    case GM_GOINACTIVE:
        probe_s(((struct gpGoInactive *)msg)->gpgi_Abort ? " [goinactive abort]" : " [goinactive]");
        return 0;
    }
    return 0;
}

int main(void)
{
    static struct Requester req;
    WORD t;

    if (!hold_init())
        return 20;

    P_SECTION("ActivateGadget() of the string gadget");
    for (t = 0; t < 7; t++) {
        static const char *const when[] = { "nothing held", "boolean gadget held", "knob held", "A dragged", "A's menus held",
                                            "active already", "B is active" };

        setup();
        probe_s(when[t]);
        if (t == 1 || t == 2)
            press_at(t);
        else if (t == 3 || t == 4) {
            if (t == 4)
                SetMenuStrip(w, &menu);
            go(100, 4);
            press(t == 4 ? IECODE_RBUTTON : IECODE_LBUTTON, TRUE);
            key(0x20);
        } else if (t == 5)
            ActivateGadget(&g[0], w, NULL);
        else if (t == 6) {
            ActivateWindow(b);
            Delay(10);
        }
        both("\n  before");
        ps_kv("\n  ActivateGadget", ActivateGadget(&g[0], w, NULL) != 0);
        both(",");
        state(&g[0]);
        key(0x20);
        both("  key");
        state(&g[0]);
        press(t == 4 ? IECODE_RBUTTON : IECODE_LBUTTON, FALSE);
        both("  release");
        state(&g[0]);
        key(0x20);
        both("  key");
        state(&g[0]);
        if (t == 4)
            ClearMenuStrip(w);
        done();
    }

    P_SECTION("ActivateGadget() in a requester, EndRequest()");
    setup();
    RemoveGList(w, &g[0], 1);
    g[0].NextGadget = NULL;
    g[0].GadgetType |= GTYP_REQGADGET;
    InitRequester(&req);
    req.LeftEdge = 20;
    req.TopEdge = 20;
    req.Width = 160;
    req.Height = 50;
    req.ReqGadget = &g[0];
    ps_kv("Request", Request(&req, w) != 0);
    Delay(5);
    ps_kv(" ActivateGadget", ActivateGadget(&g[0], w, &req) != 0);
    both(",");
    state(&g[0]);
    key(0x20);
    both("key");
    state(&g[0]);
    EndRequest(&req, w);
    both("EndRequest()");
    state(&g[0]);
    key(0x20);
    both("key");
    state(&g[0]);
    done();

    P_SECTION("a palette, ActivateGadget()");
    for (t = 0; t < 2; t++) {
        setup();
        palette();
        ps_kv("ActivateGadget", ActivateGadget(pal, w, NULL) != 0);
        both(",");
        state(pal);
        key(0x20);
        both("  key");
        state(pal);
        if (t == 0) {
            ActivateWindow(b);
            Delay(10);
            both("  B activated");
            state(pal);
        }
        start(closer, w, NULL);
        w = NULL;
        both(op_done ? "  closed" : "  CloseWindow() waits");
        probe_ch('\n');
        if (!op_done) {
            go(200, 80);
            down();
            up();
            both(op_done ? "  click, closed" : "  click, waits");
            probe_ch('\n');
        }
        FreeGadgets(gt);
        FreeVisualInfo(vi);
        done();
    }

    P_SECTION("a palette, ActivateGadget(), click");
    setup();
    palette();
    ActivateGadget(pal, w, NULL);
    both("active ");
    state(pal);
    go(200, 50);
    down();
    both("  press");
    state(pal);
    up();
    both("  release");
    state(pal);
    CloseWindow(w);
    w = NULL;
    FreeGadgets(gt);
    FreeVisualInfo(vi);
    done();

    for (t = 0; t < 7; t++) {
        static const char *const what[] = {
            "ActivateGadget(), B activated", "ActivateGadget(), removed", "ActivateGadget(), A closes", "ActivateGadget(), click beside",
            "held, B activated", "held, removed", "held, A closes"
        };

        if (!t)
            P_SECTION("a custom gadget");
        probe_s(what[t]);
        setup();
        custom.LeftEdge = 130;
        custom.TopEdge = 20;
        custom.Width = 40;
        custom.Height = 20;
        custom.Flags = GFLG_GADGHNONE;
        custom.Activation = GACT_IMMEDIATE | GACT_RELVERIFY;
        custom.GadgetType = GTYP_CUSTOMGADGET;
        custom.MutualExclude = (LONG)&hook;
        hook.h_Entry = (ULONG (*)())hookfunc;
        AddGList(w, &custom, -1, 1, NULL);
        if (t < 4)
            ActivateGadget(&custom, w, NULL);
        else {
            go(140, 30);
            down();
        }
        both("\n  start");
        state(&custom);
        key(0x20);
        both("  key");
        state(&custom);
        if (t == 0 || t == 4) {
            ActivateWindow(b);
            Delay(10);
            both("  B activated");
        } else if (t == 1 || t == 5) {
            start(remover, w, &custom);
            both(op_done ? "  removed" : "  RemoveGList() waits");
        } else if (t == 2 || t == 6) {
            start(closer, w, NULL);
            w = NULL;
            both(op_done ? "  closed" : "  CloseWindow() waits");
        } else {
            go(200, 80);
            down();
            both("  press");
        }
        state(&custom);
        if (t >= 3) {
            up();
            Delay(10);
            both(t != 3 && op_done ? "  release, done" : "  release");
            state(&custom);
        }
        done();
    }

    CloseDevice((struct IORequest *)inp);
    return 0;
}
