/*
 * Probe: the close gadget of a window with a requester: clicked, held while the
 * pointer moves (which must not drag the window), pressed before Request() is
 * called, and held while the requester ends and another one comes; with NOISYREQ and
 * without, and with an own gadget of the window in its title bar and one in its border.
 */
#include "reqgad.h"

static struct Gadget g_bar = { NULL, 100, 1, 30, 8, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_TOPBORDER, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 6, NULL };
static struct Requester g_r2;

static void c_ask(void) { Request(&g_rq, g_a); }
static void c_other(void) { EndRequest(&g_rq, g_a); Request(&g_r2, g_a); }

static void place(void) { printf("  window at %d,%d, in a requester %d\n", g_a->LeftEdge, g_a->TopEdge, (g_a->Flags & WFLG_INREQUEST) != 0); }

static void drag(WORD x)
{
    to(x, 5);
    button(IECODE_LBUTTON);
    told("pressed");
    move(g_a->LeftEdge + x + 25, g_a->TopEdge + 15, IEQUALIFIER_LEFTBUTTON);
    told("moved");
    button(LUP);
    told("released");
    place();
}

int main(void)
{
    WORD i;

    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_b = NULL;
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 130, WA_Activate, TRUE,
                         WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_IDCMP, RG_IDCMP | IDCMP_CLOSEWINDOW, TAG_END);
    AddGList(g_a, &g_bar, -1, 1, NULL);
    Delay(5);
    for (i = 0; i < 3; i++) {
        printf("%s\n", i == 0 ? "no requester" : i == 1 ? "a requester" : "NOISYREQ");
        if (i)
            Request(requester(&g_rq, 30, 30, 60, 40, NULL, i == 2 ? NOISYREQ : 0), g_a);
        quiet();
        printf(" close gadget\n");
        to(8, 5);
        button(IECODE_LBUTTON);
        button(LUP);
        told("clicked");
        drag(8);
        printf(" own gadget in the title bar\n");
        drag(115);
        if (i)
            EndRequest(&g_rq, g_a);
        quiet();
    }
    printf("held, then Request()\n");
    to(8, 5);
    button(IECODE_LBUTTON);
    requester(&g_rq, 30, 30, 60, 40, NULL, 0);
    start(c_ask);
    printf("  returns %d\n", job_ends(15));
    button(LUP);
    printf("  released: returned %d\n", job_ends(15));
    told("heard");
    printf("another requester comes while it is held\n");
    to(8, 5);
    button(IECODE_LBUTTON);
    requester(&g_r2, 130, 30, 60, 40, NULL, 0);
    start(c_other);
    printf("  returns %d\n", job_ends(15));
    button(LUP);
    printf("  released: returned %d\n", job_ends(15));
    told("heard");
    EndRequest(&g_r2, g_a);
    rg_end();
    return 0;
}
