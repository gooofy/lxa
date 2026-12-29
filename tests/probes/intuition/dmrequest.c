/*
 * Probe: the requester of SetDMRequest() and the menu button: one press, two in
 * a row, with IDCMP_REQVERIFY, with a requester that is there already.
 */
#include "dmreq.h"

static struct Requester g_r;

static void state(const char *what)
{
    printf("  %s: active %d, first %s, count %d, INREQUEST %d, menus %d", what, (g_dm.Flags & REQACTIVE) != 0,
           !g_a->FirstRequest ? "none" : g_a->FirstRequest == &g_dm ? "it" : "the other", g_a->ReqCount,
           (g_a->Flags & WFLG_INREQUEST) != 0, menus());
    if (g_dm.Flags & REQACTIVE)
        printf(", at %d,%d layer %d,%d", g_dm.LeftEdge, g_dm.TopEdge, g_dm.ReqLayer->bounds.MinX - g_a->LeftEdge,
               g_dm.ReqLayer->bounds.MinY - g_a->TopEdge);
    printf("\n");
}

static void twice(WORD wait)
{
    down();
    state("pressed");
    up();
    Delay(wait);
    state("released");
    down();
    state("pressed again");
    up();
    printf("  input goes on %d\n", finish_events());
    state("released again");
    heard();
}

static void end(void)
{
    if (g_dm.Flags & REQACTIVE) {
        printf("  Clear while it is shown %d\n", ClearDMRequest(g_a) != 0);
        printf("  Set while it is shown %d\n", SetDMRequest(g_a, &g_dm) != 0);
        down();
        state("menu button with it");
        up();
        move(180, 130, 0);
        button(IECODE_LBUTTON);
        button(IECODE_LBUTTON | IECODE_UP_PREFIX);
        move(60, 100, 0);
        finish_events();
        state("select button beside it");
        heard();
        EndRequest(&g_dm, g_a);
        state("ended");
        heard();
    }
}

/* the window is asked before it is opened */
static void verify(void)
{
    struct IntuiMessage *m;

    printf("IDCMP_REQVERIFY\n");
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_REQVERIFY);
    down();
    up();
    down();
    Delay(5);
    state("pressed twice");
    m = (struct IntuiMessage *)GetMsg(g_a->UserPort);
    printf("  asked %d %04x\n", m && m->Class == IDCMP_REQVERIFY, m ? m->Code : 0);
    up();
    state("released");
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    state("answered");
    printf("  input goes on %d\n", finish_events());
    heard();
    end();
    Delay(60);
    heard();
    down();
    up();
    down();
    Delay(5);
    m = (struct IntuiMessage *)GetMsg(g_a->UserPort);
    printf("  asked %d\n", m && m->Class == IDCMP_REQVERIFY);
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    state("answered while the button is held");
    up();
    finish_events();
    heard();
    end();
    printf("no answer\n");
    down();
    up();
    down();
    up();
    Delay(5);
    m = (struct IntuiMessage *)GetMsg(g_a->UserPort);
    printf("  asked %d\n", m && m->Class == IDCMP_REQVERIFY);
    printf("  input goes on %d\n", finish_events());
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
    move(70, 100, 0);
    button(IECODE_LBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    heard();
    down();
    state("the menu button");
    up();
    heard();
    Delay(60);
    down();
    state("and later");
    move(100, 100, IEQUALIFIER_RBUTTON);
    state("moved");
    up();
    printf("  input goes on %d\n", finish_events());
    heard();
    move(320, 100, 0);
    button(IECODE_LBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("  a click into the other window: that is active %d, input goes on %d\n", IntuitionBase->ActiveWindow == g_b,
           finish_events());
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    state("answered at last");
    heard();
    ActivateWindow(g_a);
    move(60, 100, 0);
    finish_events();
    end();
    Delay(60);
    heard();
    printf("  Request() with it: %d\n", Request(init(&g_r, 0), g_a) != 0);
    heard();
    EndRequest(&g_r, g_a);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~IDCMP_REQVERIFY);
    heard();
    Delay(60);
}

int main(void)
{
    WORD i;

    if (!setup())
        return 20;
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_REQSET | IDCMP_REQCLEAR | IDCMP_GADGETUP);
    heard();
    printf("set %d\n", SetDMRequest(g_a, init(&g_dm, 0)) != 0);
    state("set");
    printf("one press\n");
    down();
    state("pressed");
    up();
    finish_events();
    state("released");
    heard();
    Delay(60);
    heard();
    verify();
    printf("two\n");
    twice(1);
    end();
    Delay(60);
    printf("two, slowly\n");
    twice(60);
    end();
    Delay(60);
    printf("without menus\n");
    ClearMenuStrip(g_a);
    twice(1);
    end();
    ResetMenuStrip(g_a, &g_menu);
    Delay(60);
    printf("WFLG_RMBTRAP\n");
    g_a->Flags |= WFLG_RMBTRAP;
    twice(1);
    end();
    g_a->Flags &= ~WFLG_RMBTRAP;
    Delay(60);
    for (i = 0; i < 4; i++) {
        static WORD rel[4][2] = { { 5, -3 }, { 130, 30 }, { -45, -45 }, { -38, 0 } };

        printf("POINTREL, %d,%d\n", rel[i][0], rel[i][1]);
        ClearDMRequest(g_a);
        init(&g_dm, POINTREL);
        g_dm.RelLeft = rel[i][0];
        g_dm.RelTop = rel[i][1];
        SetDMRequest(g_a, &g_dm);
        twice(1);
        printf("  flags %04x\n", g_dm.Flags);
        end();
        Delay(60);
    }
    printf("Request() with that, flags %04x: ", g_dm.Flags);
    Request(&g_dm, g_a);
    state("it");
    EndRequest(&g_dm, g_a);
    heard();
    printf("another requester is there\n");
    ClearDMRequest(g_a);
    SetDMRequest(g_a, init(&g_dm, 0));
    Request(init(&g_r, 0), g_a);
    heard();
    twice(1);
    end();
    EndRequest(&g_r, g_a);
    heard();
    Delay(60);
    printf("another with NOISYREQ\n");
    Request(init(&g_r, NOISYREQ), g_a);
    heard();
    twice(1);
    end();
    EndRequest(&g_r, g_a);
    heard();
    Delay(60);
    printf("cleared %d\n", ClearDMRequest(g_a) != 0);
    twice(1);
    end();
    cleanup();
    return 0;
}
