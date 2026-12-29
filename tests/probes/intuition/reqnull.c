/*
 * Probe: gadgets of a requester drawn by calls that name no requester or the wrong one, with and
 * without GTYP_REQGADGET, while it is the front one, behind another one, and not
 * shown at all; and clicks on the gadgets of a GimmeZeroZero window.
 */
#include "reqgad.h"

static struct Gadget g_x = { NULL, 10, 10, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL };
static struct Gadget g_y = { NULL, 10, 30, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 2, NULL };
static struct Requester g_front;

/* where on the screen something is: in the requester, at the same place of the
 * window, in the front requester */
static void where(const char *what)
{
    WaitBlit();
    printf("  %s: requester %ld window %ld front %ld\n", what, ReadPixel(&g_s->RastPort, 40 + 30 + 11, 40 + 30 + 11),
           ReadPixel(&g_s->RastPort, 40 + 11, 40 + 11), ReadPixel(&g_s->RastPort, 40 + 160 + 11, 40 + 30 + 11));
}

static void draws(const char *what, UWORD type, BOOL front, BOOL shown)
{
    struct Requester *r;
    WORD i;

    for (i = 0; i < 3; i++) {
        r = i == 0 ? NULL : i == 1 ? &g_rq : &g_front;
        printf("%s, %s\n", what, i == 0 ? "none given" : i == 1 ? "it is given" : "the other one is given");
        g_x.GadgetType = type | GTYP_BOOLGADGET;
        g_x.Flags = GFLG_GADGHCOMP;
        requester(&g_rq, 30, 30, 60, 40, &g_x, 0);
        requester(&g_front, 160, 30, 60, 40, NULL, 0);
        if (shown)
            Request(&g_rq, g_a);
        if (front)
            Request(&g_front, g_a);
        where("so");
        g_x.Flags |= GFLG_SELECTED;
        RefreshGList(&g_x, g_a, r, 1);
        where("RefreshGList() selected");
        g_x.Flags &= ~GFLG_SELECTED;
        if (front)
            EndRequest(&g_front, g_a);
        if (shown)
            EndRequest(&g_rq, g_a);
        SetAPen(g_a->RPort, 0);
        RectFill(g_a->RPort, 5, 12, 290, 140);
    }
}

static void gzz(void)
{
    printf("GimmeZeroZero window\n");
    CloseWindow(g_a);
    g_a = rg_window(40, 40, 300, 150, WFLG_GIMMEZEROZERO);
    g_x.GadgetType = GTYP_BOOLGADGET;
    g_x.Flags = GFLG_GADGHCOMP;
    g_y.GadgetType = GTYP_BOOLGADGET | GTYP_GZZGADGET;
    AddGList(g_a, &g_x, -1, 1, NULL);
    AddGList(g_a, &g_y, -1, 1, NULL);
    Delay(5);
    quiet();
    to(20, 12);
    button(IECODE_LBUTTON);
    button(LUP);
    told("first, were it in the border's layer");
    to(20, g_a->BorderTop + 20);
    button(IECODE_LBUTTON);
    button(LUP);
    told("first");
    to(12, 31);
    button(IECODE_LBUTTON);
    printf("  %ld\n", ReadPixel(&g_s->RastPort, 40 + 11, 40 + 31));
    button(LUP);
    told("GTYP_GZZGADGET");
    to(20, g_a->BorderTop + 41);
    button(IECODE_LBUTTON);
    button(LUP);
    told("were it inside");
    RemoveGList(g_a, &g_x, 2);
}

int main(void)
{
    if (!rg_begin())
        return 20;
    draws("GTYP_REQGADGET", GTYP_REQGADGET, FALSE, TRUE);
    draws("without it", 0, FALSE, TRUE);
    draws("GTYP_REQGADGET, another in front", GTYP_REQGADGET, TRUE, TRUE);
    draws("GTYP_REQGADGET, not shown", GTYP_REQGADGET, FALSE, FALSE);
    gzz();
    rg_end();
    return 0;
}
