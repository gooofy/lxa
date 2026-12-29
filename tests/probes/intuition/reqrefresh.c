/*
 * Probe: Request() and EndRequest() between BeginRefresh() and EndRefresh(): what of
 * the requester and of the window is drawn, and what the window hears then.
 *
 * The layers change with a requester, and the window draws in all of it from then on, not
 * in the damage alone.  (On 3.1 the window has no ClipRects after EndRefresh() and
 * shows nothing more; that is not printed, and lxa does not do it.  A requester that was there before is still there
 * after EndRequest() in the refresh, and soon 3.1 hangs, as it does with a smart refresh
 * window: neither is tried here.)
 */
#include "reqgad.h"

static WORD g_box[] = { 0, 0, 59, 0, 59, 14, 0, 14, 0, 0 };
static struct Border g_border = { 0, 0, 3, 0, JAM1, 5, g_box, NULL };
static struct Gadget g_gad = { NULL, 20, 15, 60, 15, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, &g_border, NULL, NULL,
                               0, NULL, 5, NULL };

static LONG g_n1[4], g_n2[4];

/* every third point of a box of the screen */
static void points(LONG *n, WORD x0, WORD y0, WORD w, WORD h)
{
    WORD x, y;

    n[0] = n[1] = n[2] = n[3] = 0;
    WaitBlit();
    for (y = y0; y < y0 + h; y += 3)
        for (x = x0; x < x0 + w; x += 3)
            n[ReadPixel(&g_s->RastPort, x, y) & 3]++;
}

static void say(const char *what)
{
    struct IntuiMessage *m;
    WORD refresh = 0, set = 0, clear = 0;

    while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
        refresh += m->Class == IDCMP_REFRESHWINDOW;
        set += m->Class == IDCMP_REQSET;
        clear += m->Class == IDCMP_REQCLEAR;
        ReplyMsg((struct Message *)m);
    }
    points(g_n1, 40, 40, 300, 150);
    points(g_n2, 70, 70, 120, 60);
    printf("  %s: window %ld %ld %ld %ld, requester's place %ld %ld %ld %ld\n", what, g_n1[0], g_n1[1], g_n1[2], g_n1[3],
           g_n2[0], g_n2[1], g_n2[2], g_n2[3]);
    printf("    refresh %d set %d clear %d, LAYERREFRESH %d, damage %d\n", refresh, set, clear,
           (g_a->WLayer->Flags & LAYERREFRESH) != 0,
           g_a->WLayer->DamageList && g_a->WLayer->DamageList->RegionRectangle);
}

static void fill(WORD pen)
{
    SetAPen(g_a->RPort, pen);
    RectFill(g_a->RPort, 4, 11, 295, 147);
}

static void one(ULONG refresh, BOOL damaged)
{
    printf("%s refresh, %s\n", refresh ? "simple" : "smart", damaged ? "damaged" : "no damage");
    CloseWindow(g_a);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 150,
                         WA_DragBar, TRUE, WA_Flags, refresh, WA_IDCMP, IDCMP_REFRESHWINDOW | IDCMP_REQSET | IDCMP_REQCLEAR, TAG_END);
    BeginRefresh(g_a);
    EndRefresh(g_a, TRUE);
    fill(1);
    if (damaged) {
        struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 100, WA_Top, 60, WA_Width, 60, WA_Height, 50, TAG_END);

        CloseWindow(w);
    }
    Delay(3);
    say("so");
    BeginRefresh(g_a);
    Request(requester(&g_rq, 30, 30, 120, 60, &g_gad, 0), g_a);
    say("Request()");
    fill(3);
    say("filled");
    EndRequest(&g_rq, g_a);
    say("EndRequest()");
    EndRefresh(g_a, TRUE);
    say("EndRefresh()");
}

int main(void)
{
    WORD i;

    if (!rg_begin())
        return 20;
    for (i = 0; i < 2; i++)
        one(WFLG_SIMPLE_REFRESH, !(i & 1));
    rg_end();
    return 0;
}
