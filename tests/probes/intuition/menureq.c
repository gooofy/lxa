/*
 * Probe: the menu button in a window that has a requester.  Are the menus shown,
 * are the screen's layers held for them, and what is the program told?  Then with
 * the window's layer locked by another task, as by one that refreshes the window
 * and does not come to an end (AmigaWriter does that): input goes on.
 */
#include "menusess.h"

static struct Requester g_r1, g_r2;
static struct Gadget g_gad = { NULL, 5, 5, 20, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET,
                               NULL, NULL, NULL, 0, NULL, 1, NULL };

static void init(struct Requester *r, UWORD flags)
{
    InitRequester(r);
    r->LeftEdge = 30;
    r->TopEdge = 30;
    r->Width = 60;
    r->Height = 25;
    r->Flags = flags;
    r->BackFill = 1;
    r->ReqGadget = &g_gad;
}

static void press(const char *what)
{
    printf("%s\n", what);
    down();
    printf("  menus %d, layers free %d\n", menus(), layers_free());
    move(20, 4, IEQUALIFIER_RBUTTON);
    move(20, 15, IEQUALIFIER_RBUTTON);
    printf("  over the item: menus %d, layers free %d\n", menus(), layers_free());
    up();
    printf("  input goes on %d, menus %d\n", finish_events(), menus());
    messages();
    move(60, 100, 0);
    finish_events();
    messages();
}

/* the select button and keys, one of them that of the menu item */
static void others(void)
{
    button(IECODE_LBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
    event(IECLASS_RAWKEY, 0x17, IEQUALIFIER_RCOMMAND, 0, 0);
    event(IECLASS_RAWKEY, 0x17 | IECODE_UP_PREFIX, IEQUALIFIER_RCOMMAND, 0, 0);
    Delay(5);
    printf("  other input goes on %d\n", finish_events());
    messages();
}

/* does it hear of pointer moves and ticks? */
static void hears(const char *what)
{
    struct IntuiMessage *m;
    ULONG classes = 0;

    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_MOUSEMOVE | IDCMP_INTUITICKS);
    ReportMouse(TRUE, g_a);
    move(70, 110, 0);
    move(80, 120, 0);
    Delay(25);
    ReportMouse(FALSE, g_a);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~(IDCMP_MOUSEMOVE | IDCMP_INTUITICKS));
    while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
        classes |= m->Class;
        ReplyMsg((struct Message *)m);
    }
    move(60, 100, 0);
    finish_events();
    messages();
    printf("%s: moves %d, ticks %d\n", what, (classes & IDCMP_MOUSEMOVE) != 0, (classes & IDCMP_INTUITICKS) != 0);
}

static void second(void) { Request(&g_r2, g_a); }

int main(void)
{
    BOOL returned;

    if (!setup())
        return 20;
    messages();
    g_item.Flags |= COMMSEQ;
    g_item.Command = 'I';
    ResetMenuStrip(g_a, &g_menu);
    press("no requester");
    others();
    init(&g_r1, 0);
    printf("Request %d\n", Request(&g_r1, g_a) != 0);
    press("with one");
    others();
    EndRequest(&g_r1, g_a);
    press("it is gone");
    init(&g_r1, NOREQBACKFILL);
    Request(&g_r1, g_a);
    press("one that is not filled");
    EndRequest(&g_r1, g_a);
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_MENUVERIFY);
    init(&g_r1, 0);
    Request(&g_r1, g_a);
    press("IDCMP_MENUVERIFY");
    EndRequest(&g_r1, g_a);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~IDCMP_MENUVERIFY);
    init(&g_r1, NOISYREQ);
    Request(&g_r1, g_a);
    press("NOISYREQ");
    others();
    EndRequest(&g_r1, g_a);
    init(&g_r1, 0);
    Request(&g_r1, g_b);
    press("another window has one");
    EndRequest(&g_r1, g_b);
    g_a->Flags |= WFLG_RMBTRAP;
    press("WFLG_RMBTRAP");
    init(&g_r1, 0);
    Request(&g_r1, g_a);
    press("WFLG_RMBTRAP and a requester");
    EndRequest(&g_r1, g_a);
    g_a->Flags &= ~WFLG_RMBTRAP;
    InitRequester(&g_r1);
    printf("Request %d of an empty one, its layer %s\n", Request(&g_r1, g_a) != 0,
           !g_r1.ReqLayer ? "none" : g_r1.ReqLayer == g_a->WLayer ? "the window's" : "of its own");
    press("with that");
    others();
    EndRequest(&g_r1, g_a);

    hears("no requester");
    init(&g_r1, 0);
    Request(&g_r1, g_a);
    hears("with one");
    EndRequest(&g_r1, g_a);
    init(&g_r1, NOISYREQ);
    Request(&g_r1, g_a);
    hears("NOISYREQ");
    init(&g_r2, 0);
    Request(&g_r2, g_a);
    hears("one without it in front");
    EndRequest(&g_r2, g_a);
    EndRequest(&g_r1, g_a);

    init(&g_r1, 0);
    Request(&g_r1, g_a);
    hold(g_a->WLayer);
    press("with one, and the window's layer is held");
    unhold();
    EndRequest(&g_r1, g_a);

    init(&g_r2, 0);
    hold(g_a->WLayer);
    start(second);
    returned = job_ends(25);
    printf("Request() with the layer held returns %d, WFLG_INREQUEST %d REQACTIVE %d\n", returned,
           (g_a->Flags & WFLG_INREQUEST) != 0, (g_r2.Flags & REQACTIVE) != 0);
    press("while it waits");
    unhold();
    printf("now it returns %d\n", job_ends(50));
    EndRequest(&g_r2, g_a);
    messages();
    InitRequester(&g_r2);
    hold(g_a->WLayer);
    start(second);
    returned = job_ends(25);
    printf("Request() of an empty one with the layer held returns %d, WFLG_INREQUEST %d\n", returned,
           (g_a->Flags & WFLG_INREQUEST) != 0);
    press("with that");
    unhold();
    printf("now it returns %d\n", job_ends(50));
    EndRequest(&g_r2, g_a);
    messages();
    press("at the end");
    cleanup();
    return 0;
}
