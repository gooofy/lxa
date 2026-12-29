/*
 * Probe: whose are keys and buttons in a window with requesters?  Several of
 * them, NOISYREQ in some; a window that waits for the menus of another
 * (MENUWAITING) and opens one meanwhile; a console unit on the window.
 */
#include "menusess.h"
#include <devices/conunit.h>

static struct Requester g_r1, g_r2, g_r3;
static struct Gadget g_gad = { NULL, 5, 5, 20, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET,
                               NULL, NULL, NULL, 0, NULL, 1, NULL };

static struct Requester *init(struct Requester *r, UWORD flags)
{
    InitRequester(r);
    r->LeftEdge = 30;
    r->TopEdge = 30;
    r->Width = 60;
    r->Height = 25;
    r->Flags = flags;
    r->BackFill = 1;
    r->ReqGadget = &g_gad;
    return r;
}

static const char *name(struct IntuiMessage *m)
{
    switch (m->Class) {
    case IDCMP_MENUPICK:     return "MENUPICK";
    case IDCMP_MOUSEBUTTONS: return "MOUSEBUTTONS";
    case IDCMP_RAWKEY:       return "RAWKEY";
    case IDCMP_MENUVERIFY:   return "MENUVERIFY";
    case IDCMP_REQSET:       return "REQSET";
    case IDCMP_REQCLEAR:     return "REQCLEAR";
    }
    return "other";
}

static void heard(const char *who, struct Window *w)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        printf("  %s: %s %04x\n", who, name(m), m->Code);
        ReplyMsg((struct Message *)m);
    }
}

static void both(void)
{
    heard("it", g_a);
    heard("other", g_b);
}

static void input(const char *what)
{
    printf("%s\n", what);
    button(IECODE_LBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
    Delay(3);
    down();
    printf("  menus %d, layers free %d\n", menus(), layers_free());
    up();
    printf("  input goes on %d\n", finish_events());
    both();
}

static void ask_a(void) { Request(&g_r1, g_a); }
static void ask_b(void) { Request(&g_r1, g_b); }

/* g_b is told to wait, and opens a requester before or after it answers */
static void waits(const char *what, UWORD flags, WORD when, BOOL strip)
{
    struct IntuiMessage *m;

    printf("the other waits, %s, %s\n", what, strip ? "menus" : "no menus");
    if (!strip)
        ClearMenuStrip(g_a);
    ModifyIDCMP(g_b, g_b->IDCMPFlags | IDCMP_MENUVERIFY);
    init(&g_r1, flags);
    if (when == 0)
        Request(&g_r1, g_b);
    both();
    down();
    Delay(3);
    m = (struct IntuiMessage *)GetMsg(g_b->UserPort);
    printf("  asked %d %04x\n", m && m->Class == IDCMP_MENUVERIFY, m ? m->Code : 0);
    if (when == 1) {
        start(ask_b);
        job_ends(10);
    }
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    if (when == 2) {
        start(ask_b);
        job_ends(10);
    }
    printf("  menus %d, requester %d\n", menus(), g_b->FirstRequest != NULL);
    up();
    if (when == 1 || when == 2)
        job_ends(50);
    printf("  input goes on %d\n", finish_events());
    Delay(3);
    both();
    if (when < 3)
        EndRequest(&g_r1, g_b);
    ModifyIDCMP(g_b, g_b->IDCMPFlags & ~IDCMP_MENUVERIFY);
    ResetMenuStrip(g_a, &g_menu);
    both();
}

/* the active window opens one while its own menus are asked for */
static void hot(UWORD flags)
{
    struct IntuiMessage *m;

    printf("its own, asked MENUHOT, flags %04x\n", flags);
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_MENUVERIFY);
    both();
    down();
    Delay(3);
    m = (struct IntuiMessage *)GetMsg(g_a->UserPort);
    printf("  asked %d %04x\n", m && m->Class == IDCMP_MENUVERIFY, m ? m->Code : 0);
    init(&g_r1, flags);
    start(ask_a);
    printf("  Request() returns %d\n", job_ends(10));
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    printf("  menus %d\n", menus());
    up();
    printf("  it has returned %d\n", job_ends(50));
    printf("  input goes on %d\n", finish_events());
    both();
    EndRequest(&g_r1, g_a);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~IDCMP_MENUVERIFY);
    both();
}

/* requesters of windows on another screen, and with the button held but no menus */
static struct Window *g_there;

static void ask_there(void) { Request(&g_r1, g_there); }
static void end_there(void) { EndRequest(&g_r1, g_there); }
static void end_b(void) { EndRequest(&g_r1, g_b); }

static void held(const char *what, void (*call)(void), BOOL trap)
{
    printf("menu button held%s: %s", trap ? ", WFLG_RMBTRAP" : "", what);
    if (trap)
        g_a->Flags |= WFLG_RMBTRAP;
    down();
    start(call);
    printf(" returns %d", job_ends(10));
    up();
    printf(", then %d, input goes on %d\n", job_ends(50), finish_events());
    if (trap)
        g_a->Flags &= ~WFLG_RMBTRAP;
    Delay(3);
    both();
}

static void others(void)
{
    struct Screen *s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000, SA_Behind,
                                      TRUE, TAG_END);

    g_there = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Width, 200, WA_Height, 100, WA_Activate, FALSE,
                             TAG_END);
    init(&g_r1, 0);
    held("Request() there", ask_there, FALSE);
    held("EndRequest() there", end_there, FALSE);
    held("Request() there", ask_there, TRUE);
    held("EndRequest() there", end_there, TRUE);
    held("Request() of the other", ask_b, FALSE);
    held("EndRequest() of the other", end_b, FALSE);
    held("Request() of the other", ask_b, TRUE);
    held("EndRequest() of the other", end_b, TRUE);
    ClearMenuStrip(g_a);
    held("no menus, Request() of the other", ask_b, FALSE);
    held("no menus, EndRequest() of the other", end_b, FALSE);
    ResetMenuStrip(g_a, &g_menu);
    CloseWindow(g_there);
    CloseScreen(s);
}

static void console(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io)), read;
    static char buf[32];
    ULONG idcmp = g_a->IDCMPFlags;
    WORD i;

    ModifyIDCMP(g_a, IDCMP_MENUPICK);
    io->io_Data = g_a;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0)) {
        printf("no console\n");
        return;
    }
    for (i = 0; i < 5; i++) {
        static const char *what[] = { "no requester", "one", "NOISYREQ", "one behind NOISYREQ", "none again" };

        if (i == 1 || i == 3)
            Request(init(&g_r1, 0), g_a);
        if (i == 2 || i == 3)
            Request(init(&g_r2, NOISYREQ), g_a);
        event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
        event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
        event(IECLASS_RAWKEY, 0x21, 0, 0, 0);
        event(IECLASS_RAWKEY, 0x21 | IECODE_UP_PREFIX, 0, 0, 0);
        Delay(5);
        finish_events();
        if (i == 2 || i == 3)
            EndRequest(&g_r2, g_a);
        if (i == 1 || i == 3)
            EndRequest(&g_r1, g_a);
        read = *io;
        read.io_Command = CMD_READ;
        read.io_Data = buf;
        read.io_Length = sizeof(buf);
        SendIO((struct IORequest *)&read);
        Delay(3);
        if (CheckIO((struct IORequest *)&read)) {
            WaitIO((struct IORequest *)&read);
            printf("console, %s: reads %ld, first %02x\n", what[i], read.io_Actual, buf[0]);
        } else {
            AbortIO((struct IORequest *)&read);
            WaitIO((struct IORequest *)&read);
            printf("console, %s: nothing\n", what[i]);
        }
    }
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    ModifyIDCMP(g_a, idcmp);
}

int main(void)
{
    if (!setup())
        return 20;
    both();
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_REQSET | IDCMP_REQCLEAR);
    input("no requester");
    Request(init(&g_r1, NOISYREQ), g_a);
    Request(init(&g_r2, 0), g_a);
    input("an ordinary one before NOISYREQ");
    Request(init(&g_r3, NOISYREQ), g_a);
    input("NOISYREQ, ordinary, NOISYREQ");
    EndRequest(&g_r2, g_a);
    input("NOISYREQ twice");
    EndRequest(&g_r3, g_a);
    EndRequest(&g_r1, g_a);
    Request(init(&g_r1, 0), g_a);
    Request(init(&g_r2, NOISYREQ), g_a);
    input("NOISYREQ before an ordinary one");
    EndRequest(&g_r1, g_a);
    input("the ordinary one is gone");
    EndRequest(&g_r2, g_a);
    waits("no requester", 0, 3, TRUE);
    waits("no requester", 0, 3, FALSE);
    waits("has one", 0, 0, TRUE);
    waits("has NOISYREQ", NOISYREQ, 0, TRUE);
    waits("opens one before it answers", 0, 1, TRUE);
    waits("opens one before it answers", 0, 1, FALSE);
    waits("opens NOISYREQ before it answers", NOISYREQ, 1, TRUE);
    waits("opens one after it answered", 0, 2, FALSE);
    hot(0);
    hot(NOISYREQ);
    others();
    console();
    cleanup();
    return 0;
}
