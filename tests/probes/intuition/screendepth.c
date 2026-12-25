/*
 * Probe (Phase 281): how the user gets at another screen: the depth gadget
 * in a screen's title bar and the left Amiga key with N and M.  KickPascal's
 * 3D demo leaves two screens open when it ends; its editor is behind them.
 *
 * Printed are the order of the screens after each step, which window is
 * active, what the windows are told and, while the gadget is held, whether
 * its picture changed.  Also: what happens while the user holds something
 * else, or holds the depth gadget and does something else.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <exec/interrupts.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_wb, *g_a, *g_b;
static struct Window *g_win;            /* on screen A */
static ULONG g_picture;

static void event(UBYTE class, UBYTE subclass, UWORD code, UWORD qualifier, APTR address)
{
    struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_SubClass = subclass;
    ie.ie_Code = code;
    ie.ie_Qualifier = qualifier;
    ie.ie_EventAddress = address;
    g_ireq->io_Command = IND_WRITEEVENT;
    g_ireq->io_Data = (APTR)&ie;
    g_ireq->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_ireq);
    Delay(class == IECLASS_NEWPOINTERPOS || (class == IECLASS_RAWKEY && !(code & IECODE_UP_PREFIX)) ? 2 : 5);
}

static void state(const char *label)
{
    struct IntuiMessage *m;
    struct Screen *s;

    probe_s("  ");
    probe_s(label);
    probe_ch(':');
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        probe_s(s == g_wb ? " wb" : s == g_a ? " A" : s == g_b ? " B" : " other");
    s = IntuitionBase->ActiveScreen;
    probe_s(", active ");
    probe_s(!s ? "none" : s == g_wb ? "wb" : s == g_a ? "A" : s == g_b ? "B" : "other");
    if (g_win) {
        probe_s(IntuitionBase->ActiveWindow == g_win ? ", window active" : ", window not active");
        while ((m = (struct IntuiMessage *)GetMsg(g_win->UserPort))) {
            if (m->Class == IDCMP_MENUPICK || m->Class == IDCMP_GADGETDOWN || m->Class == IDCMP_GADGETUP) {
                probe_s(m->Class == IDCMP_MENUPICK ? " menupick " :
                        m->Class == IDCMP_GADGETDOWN ? " gadgetdown" : " gadgetup");
                if (m->Class == IDCMP_MENUPICK)     /* a boolean gadget's code is undefined */
                    probe_hex(m->Code, 4);
                ReplyMsg((struct Message *)m);
                continue;
            }
            probe_s(m->Class == IDCMP_MOUSEBUTTONS ? " button " : m->Class == IDCMP_RAWKEY ? " key " :
                    m->Class == IDCMP_ACTIVEWINDOW ? " activated " : " deactivated ");
            probe_hex(m->Code, 2);
            ReplyMsg((struct Message *)m);
        }
    }
    probe_ch('\n');
}

/* the depth gadget's pixels on the screen */
static ULONG picture(struct Screen *s)
{
    ULONG sum = 0;
    WORD x, y;

    for (y = 0; y <= s->BarHeight; y++)
        for (x = s->Width - 24; x < s->Width; x++)
            sum = (sum << 1 | sum >> 31) ^ ReadPixel(&s->RastPort, x, y);
    return sum;
}

static void changed(struct Screen *s)
{
    probe_s(picture(s) == g_picture ? "  picture: as before\n" : "  picture: changed\n");
}

static void point(struct Screen *s, WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, 0, down ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE, NULL);
}

static void menu_button(BOOL down)
{
    event(IECLASS_RAWMOUSE, 0, down ? IECODE_RBUTTON : IECODE_RBUTTON | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE, NULL);
}

static void click(struct Screen *s, WORD x)
{
    point(s, x, 5);
    g_picture = picture(s);
    button(TRUE);
    state("down");
    changed(s);
    button(FALSE);
    state("up");
    changed(s);
}

static void key(UWORD code, UWORD qualifier)
{
    event(IECLASS_RAWKEY, 0, code, qualifier, NULL);
    event(IECLASS_RAWKEY, 0, code | IECODE_UP_PREFIX, qualifier, NULL);
}

static struct Screen *screen(const char *title, ULONG tag, ULONG value)
{
    return OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Title, title,
                          tag, value, TAG_END);
}

static struct Window *window(WORD top, ULONG tag)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, g_a, WA_Left, 500, WA_Top, top, WA_Width, 140,
                                      WA_Height, 80, WA_Borderless, TRUE, WA_Activate, TRUE,
                                      WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_ACTIVEWINDOW |
                                      IDCMP_INACTIVEWINDOW, tag, TRUE, TAG_END);
    Delay(10);
    return w;
}

static UBYTE g_buffer[16];
static struct StringInfo g_sinfo = {g_buffer, NULL, 0, sizeof(g_buffer)};
static struct Gadget g_string = {NULL, 10, 10, 100, 12, GFLG_GADGHCOMP, 0, GTYP_STRGADGET, NULL, NULL, NULL, 0,
                                 &g_sinfo};

static struct IntuiText g_item_text = {0, 1, JAM1, 1, 1, NULL, (UBYTE *)"Item", NULL};
static struct MenuItem g_item = {NULL, 0, 0, 80, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, (APTR)&g_item_text};
static struct Menu g_menu = {NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &g_item};
static struct Gadget g_button = {NULL, 10, 30, 60, 20, GFLG_GADGHCOMP, GACT_IMMEDIATE | GACT_RELVERIFY,
                                 GTYP_BOOLGADGET};

/* swallows the release of the select button */
static ULONG __saveds swallow(register struct InputEvent *list __asm("a0"), register APTR data __asm("a1"))
{
    struct InputEvent *ie;

    (void)data;
    for (ie = list; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX))
            ie->ie_Class = IECLASS_NULL;
    return (ULONG)list;
}

static struct Interrupt g_handler;

static void handler(UWORD command)
{
    g_handler.is_Node.ln_Type = NT_INTERRUPT;
    g_handler.is_Node.ln_Pri = 100;
    g_handler.is_Code = (VOID (*)())swallow;
    g_ireq->io_Command = command;
    g_ireq->io_Data = (APTR)&g_handler;
    DoIO((struct IORequest *)g_ireq);
}

static void amiga_key(UWORD code)
{
    key(code, IEQUALIFIER_LCOMMAND);
    state(code == 0x36 ? "left Amiga N" : "left Amiga M");
}

/* A in front, B behind it, the Workbench last */
static void in_order(void)
{
    ScreenToFront(g_b);
    ScreenToFront(g_a);
    ActivateWindow(g_win);
    Delay(5);
    state("in order");
}

/* nothing is held any more: everything works again */
static void let_go(void)
{
    ScreenToFront(g_a);
    Delay(5);
    point(g_a, 400, 100);
    button(TRUE);
    state("down in the window");
    button(FALSE);
    state("up");
    key(0x20, 0);
    state("key a");
    amiga_key(0x36);
    ScreenToFront(g_b);
    Delay(5);
    state("B to front");
    click(g_b, 630);
    ScreenToBack(g_wb);
}

/* only the buttons the window hears of */
static void buttons(const char *label)
{
    struct IntuiMessage *m;

    probe_s("  ");
    probe_s(label);
    probe_ch(':');
    while ((m = (struct IntuiMessage *)GetMsg(g_win->UserPort))) {
        if (m->Class == IDCMP_MOUSEBUTTONS || m->Class == IDCMP_MENUPICK) {
            probe_s(m->Class == IDCMP_MENUPICK ? " menupick " : " button ");
            probe_hex(m->Code, 4);
        }
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
}

/* B without windows is in front, the active window is on A */
static void other_screen(void)
{
    WORD i;

    P_SECTION("clicks on a screen without windows");
    in_order();
    ScreenToFront(g_b);
    Delay(5);
    point(g_b, 300, 5);
    button(TRUE);
    state("title bar, down");
    button(FALSE);
    state("up");
    point(g_b, 300, 100);
    button(TRUE);
    buttons("body, down");
    button(FALSE);
    buttons("up");

    for (i = 0; i < 3; i++) {
        P_SECTION(i == 2 ? "menu button there, WFLG_RMBTRAP" : i ? "menu button there, with menus" :
                  "menu button there");
        if (i == 1)
            SetMenuStrip(g_win, &g_menu);
        if (i == 2) {
            Forbid();
            g_win->Flags |= WFLG_RMBTRAP;
            Permit();
        }
        in_order();
        ScreenToFront(g_b);
        Delay(5);
        point(g_b, 300, 100);
        menu_button(TRUE);
        state("down");
        ScreenToBack(g_b);
        Delay(5);
        state("B to back");
        menu_button(FALSE);
        state("up");
        ScreenToFront(g_b);
        Delay(5);
        point(g_b, 20, 5);
        menu_button(TRUE);
        state("title bar, down");
        menu_button(FALSE);
        state("up");
        if (i == 1)
            ClearMenuStrip(g_win);
    }
    Forbid();
    g_win->Flags &= ~WFLG_RMBTRAP;
    Permit();

    P_SECTION("pressed in the window, let go over the other screen");
    in_order();
    point(g_a, 400, 100);
    button(TRUE);
    state("down");
    ScreenToFront(g_b);
    Delay(5);
    button(FALSE);
    state("up");

    P_SECTION("select button pressed while the menu button is held, let go after it");
    in_order();
    point(g_a, 400, 100);
    menu_button(TRUE);
    button(TRUE);
    menu_button(FALSE);
    state("menu button up");
    button(FALSE);
    state("up");

    P_SECTION("pressed over the other screen, let go in the window");
    in_order();
    MoveScreen(g_a, 0, 40);
    Delay(5);
    point(g_b, 300, 20);        /* (its title bar would drag it) */
    button(TRUE);
    buttons("down");
    point(g_a, 400, 100);
    button(FALSE);
    buttons("up");
    button(TRUE);
    buttons("down");
    button(FALSE);
    buttons("up");
    MoveScreen(g_a, 0, -40);
}

static void holding(void)
{
    struct Window *w;
    WORD i;

    g_win = OpenWindowTags(NULL, WA_CustomScreen, g_a, WA_Left, 300, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                           WA_MinWidth, 100, WA_MinHeight, 40, WA_MaxWidth, 400, WA_MaxHeight, 120,
                           WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_Activate, TRUE, WA_Title, "Window",
                           WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW |
                           IDCMP_MENUPICK | IDCMP_GADGETDOWN | IDCMP_GADGETUP, TAG_END);
    Delay(10);

    P_SECTION("menu button held, no menus");
    in_order();
    point(g_a, 400, 100);
    menu_button(TRUE);
    amiga_key(0x37);
    key(0x20, 0);
    state("key a");
    point(g_a, 630, 5);
    g_picture = picture(g_a);
    button(TRUE);
    state("select button down on the depth gadget");
    changed(g_a);
    button(FALSE);
    state("up");
    point(g_a, 400, 100);
    button(TRUE);
    state("down in the window");
    button(FALSE);
    state("up");
    menu_button(FALSE);
    state("menu button up");

    P_SECTION("menu button held, no menus, ActivateWindow()");
    in_order();
    w = OpenWindowTags(NULL, WA_CustomScreen, g_a, WA_Left, 20, WA_Top, 60, WA_Width, 100, WA_Height, 40, TAG_END);
    point(g_a, 400, 100);
    menu_button(TRUE);
    ActivateWindow(w);
    Delay(5);
    state("called");
    menu_button(FALSE);
    state("menu button up");
    ActivateWindow(g_win);
    Delay(5);
    CloseWindow(w);

    other_screen();

    for (i = 0; i < 7; i++) {
        static const char *const name[] = {
            "menu button let go over a screen without windows", "... with menus",
            "menu button held, a screen without windows comes to the front", "... with menus",
            "window dragged, M, menu button, let go one after the other", "... with menus, window moved",
            "window sized, M, menu button, with menus"};

        P_SECTION(name[i]);
        if (i == 1 || i == 3 || i > 4)
            SetMenuStrip(g_win, &g_menu);
        in_order();
        if (i < 2) {
            MoveScreen(g_a, 0, 40);
            Delay(5);
        }
        if (i < 4)
            point(g_a, 400, 100);
        else {
            WORD x = g_win->LeftEdge + (i == 6 ? g_win->Width - 5 : 80);
            WORD y = g_win->TopEdge + (i == 6 ? g_win->Height - 4 : 4);

            point(g_a, x, y);
            button(TRUE);
            if (i > 4)
                point(g_a, x + 20, y + 10);
            amiga_key(0x37);
        }
        menu_button(TRUE);
        if (i >= 4)
            Delay(10);
        state("menu button down");
        if (i >= 4)
            P_BOOL("menu state", g_win->Flags & WFLG_MENUSTATE);
        if (i < 2)
            point(g_b, 300, 20);
        else if (i < 4) {
            ScreenToFront(g_b);
            Delay(5);
            state("B to front");
            ScreenToBack(g_a);
            Delay(5);
            state("A to back");
        } else {
            button(FALSE);
            Delay(10);
            state("select button up");
        }
        menu_button(FALSE);
        state("menu button up");
        P_LONG("left", g_win->LeftEdge);
        P_LONG("top", g_win->TopEdge);
        P_LONG("width", g_win->Width);
        P_LONG("height", g_win->Height);
        if (i < 2)
            MoveScreen(g_a, 0, -40);
        let_go();
        if (i == 1 || i == 3 || i > 4)
            ClearMenuStrip(g_win);
    }

    SetMenuStrip(g_win, &g_menu);
    for (i = 0; i < 2; i++) {
        P_SECTION(i ? "menu open, N" : "menu open, M");
        if (i)
            ScreenToBack(g_wb);
        in_order();
        point(g_a, 20, 5);
        menu_button(TRUE);
        point(g_a, 20, 16);
        amiga_key(i ? 0x36 : 0x37);
        menu_button(FALSE);
        state("up");
        Delay(10);
        state("later");
    }

    P_SECTION("menu open, select button");
    in_order();
    point(g_a, 20, 5);
    menu_button(TRUE);
    point(g_a, 630, 5);
    g_picture = picture(g_a);
    button(TRUE);
    state("down on the depth gadget");
    changed(g_a);
    button(FALSE);
    state("up");
    point(g_a, 400, 100);
    button(TRUE);
    state("down in the window");
    button(FALSE);
    state("up");
    menu_button(FALSE);
    state("menu button up");

    P_SECTION("select button held in the window, menu button");
    in_order();
    point(g_a, 400, 100);
    button(TRUE);
    state("down");
    menu_button(TRUE);
    state("menu button down");
    P_BOOL("menu state", g_win->Flags & WFLG_MENUSTATE);
    button(FALSE);
    state("up");
    menu_button(FALSE);
    state("menu button up");

    P_SECTION("depth gadget held, menu button");
    in_order();
    point(g_a, 630, 5);
    button(TRUE);
    state("down");
    g_picture = picture(g_a);
    menu_button(TRUE);
    state("menu button down");
    P_BOOL("menu state", g_win->Flags & WFLG_MENUSTATE);
    changed(g_a);
    menu_button(FALSE);
    state("menu button up");
    button(FALSE);
    state("up");

    for (i = 0; i < 2; i++) {
        P_SECTION(i ? "depth gadget held, N" : "depth gadget held, M");
        in_order();
        point(g_a, 630, 5);
        button(TRUE);
        amiga_key(i ? 0x36 : 0x37);
        button(FALSE);
        state("up");
    }
    for (i = 0; i < 2; i++) {
        P_SECTION(i ? "depth gadget held, M, pointer away and back" : "depth gadget held, M, pointer away");
        in_order();
        point(g_a, 630, 5);
        g_picture = picture(g_a);
        button(TRUE);
        amiga_key(0x37);
        changed(g_a);
        point(g_b, 300, 100);
        changed(g_a);
        if (i) {
            point(g_b, 630, 5);
            changed(g_a);
        }
        button(FALSE);
        state("up");
        changed(g_a);
    }

    P_SECTION("depth gadget held, ActivateWindow()");
    in_order();
    point(g_a, 630, 5);
    button(TRUE);
    w = OpenWindowTags(NULL, WA_CustomScreen, g_a, WA_Left, 20, WA_Top, 60, WA_Width, 100, WA_Height, 40, TAG_END);
    ActivateWindow(w);
    Delay(5);
    state("called");
    point(g_a, 300, 30);
    button(FALSE);
    state("up");
    ActivateWindow(g_win);
    Delay(5);
    CloseWindow(w);

    for (i = 0; i < 6; i++) {
        static const char *const name[] = {"window dragged, M", "window dragged, N", "window dragged, M N",
                                           "window dragged, N M", "window dragged, M M", "window sized, M"};

        P_SECTION(name[i]);
        in_order();
        if (i == 5)
            point(g_a, g_win->LeftEdge + g_win->Width - 5, g_win->TopEdge + g_win->Height - 4);
        else
            point(g_a, g_win->LeftEdge + 80, g_win->TopEdge + 4);
        button(TRUE);
        amiga_key(i == 1 || i == 3 ? 0x36 : 0x37);
        if (i >= 2 && i <= 4)
            amiga_key(i == 2 ? 0x36 : 0x37);
        button(FALSE);
        Delay(10);          /* the screens change one after the other */
        state("up");
    }

    w = g_win;
    g_win = OpenWindowTags(NULL, WA_CustomScreen, g_wb, WA_Left, 300, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                           WA_DragBar, TRUE, WA_Activate, TRUE, WA_Title, "Window", WA_IDCMP, IDCMP_RAWKEY, TAG_END);
    for (i = 0; i < 3; i++) {
        P_SECTION(i == 2 ? "window on the Workbench dragged, N M" : i ? "window on the Workbench dragged, M N" :
                  "window on the Workbench dragged, M");
        ScreenToFront(g_b);
        ScreenToFront(g_a);
        ScreenToFront(g_wb);
        ActivateWindow(g_win);
        Delay(5);
        point(g_wb, 380, 64);
        button(TRUE);
        amiga_key(i == 2 ? 0x36 : 0x37);
        if (i)
            amiga_key(i == 2 ? 0x37 : 0x36);
        button(FALSE);
        Delay(10);
        state("up");
    }
    CloseWindow(g_win);
    g_win = w;
    ScreenToBack(g_wb);

    P_SECTION("a program's gadget held");
    AddGList(g_win, &g_button, -1, 1, NULL);
    RefreshGList(&g_button, g_win, NULL, 1);
    for (i = 0; i < 2; i++) {
        in_order();
        point(g_a, g_win->LeftEdge + 30, g_win->TopEdge + 40);
        button(TRUE);
        state("down");
        amiga_key(i ? 0x36 : 0x37);
        button(FALSE);
        state("up");
    }
    RemoveGList(g_win, &g_button, 1);

    for (i = 0; i < 2; i++) {
        P_SECTION(i ? "release lost, then the menu button" : "release lost, then a click in the window");
        in_order();
        point(g_a, 630, 5);
        g_picture = picture(g_a);
        handler(IND_ADDHANDLER);
        button(TRUE);
        button(FALSE);
        handler(IND_REMHANDLER);
        state("release swallowed");
        changed(g_a);
        point(g_a, g_win->LeftEdge + 80, g_win->TopEdge + 40);
        changed(g_a);
        if (i) {
            menu_button(TRUE);
            state("menu button down");
            menu_button(FALSE);
            state("menu button up");
        }
        button(TRUE);
        state("down");
        button(FALSE);
        state("up");
        button(TRUE);
        state("down");
        button(FALSE);
        state("up");
    }

    P_SECTION("release lost, then the depth gadget again");
    in_order();
    point(g_a, 630, 5);
    handler(IND_ADDHANDLER);
    button(TRUE);
    button(FALSE);
    handler(IND_REMHANDLER);
    state("release swallowed");
    click(g_a, 630);

    ClearMenuStrip(g_win);
    CloseWindow(g_win);
    g_win = NULL;
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq ||
        OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_wb = LockPubScreen(NULL);
    g_b = screen("B", TAG_IGNORE, 0);
    g_a = screen("A", TAG_IGNORE, 0);

    P_SECTION("screens without windows");
    state("opened");
    click(g_a, 635);
    ScreenToFront(g_a);
    probe_s(" left edge of the gadget\n");
    click(g_a, 617);
    click(g_a, 616);
    ScreenToFront(g_a);

    P_SECTION("let go beside it");
    point(g_a, 630, 5);
    g_picture = picture(g_a);
    button(TRUE);
    changed(g_a);
    point(g_a, 300, 100);
    changed(g_a);
    point(g_a, 630, 5);
    changed(g_a);
    point(g_a, 300, 100);
    button(FALSE);
    state("up");
    changed(g_a);

    P_SECTION("a window on the screen");
    g_win = window(40, TAG_IGNORE);
    state("opened");
    click(g_a, 630);
    ScreenToFront(g_a);
    state("to front");

    P_SECTION("while a string gadget is active");
    AddGList(g_win, &g_string, -1, 1, NULL);
    ActivateGadget(&g_string, g_win, NULL);
    Delay(5);
    key(0x20, 0);
    P_STR("typed", g_buffer);
    click(g_a, 630);
    ScreenToFront(g_a);
    key(0x20, 0);
    P_STR("typed", g_buffer);
    state("then");
    ActivateGadget(&g_string, g_win, NULL);
    Delay(5);
    key(0x37, IEQUALIFIER_LCOMMAND);
    state("left Amiga M");
    ScreenToFront(g_a);
    key(0x20, 0);
    P_STR("typed", g_buffer);
    point(g_a, 520, 100);
    button(TRUE);
    button(FALSE);
    state("click in the window");
    RemoveGList(g_win, &g_string, 1);

    P_SECTION("keys");
    key(0x37, IEQUALIFIER_LCOMMAND);
    state("left Amiga M");
    key(0x37, IEQUALIFIER_LCOMMAND);
    state("left Amiga M");
    key(0x36, IEQUALIFIER_LCOMMAND);
    state("left Amiga N");
    key(0x37, IEQUALIFIER_LCOMMAND);
    state("left Amiga M");
    event(IECLASS_RAWKEY, 0, 0x37, IEQUALIFIER_LCOMMAND | IEQUALIFIER_REPEAT, NULL);
    state("left Amiga M, repeated");
    event(IECLASS_RAWKEY, 0, 0x37, IEQUALIFIER_LCOMMAND | IEQUALIFIER_REPEAT, NULL);
    state("left Amiga M, repeated");
    key(0x36, IEQUALIFIER_LCOMMAND | IEQUALIFIER_LSHIFT);
    state("left Amiga shift N");
    ScreenToFront(g_a);
    key(0x37, IEQUALIFIER_RCOMMAND);
    state("right Amiga M");
    key(0x36, IEQUALIFIER_RCOMMAND);
    state("right Amiga N");
    CloseWindow(g_win);

    P_SECTION("a window over the title bar");
    g_win = window(0, TAG_IGNORE);
    click(g_a, 630);
    CloseWindow(g_win);

    P_SECTION("a backdrop window behind the title bar");
    g_win = window(0, WA_Backdrop);
    click(g_a, 630);
    ScreenToFront(g_a);
    ShowTitle(g_a, FALSE);
    probe_s(" title bar hidden\n");
    click(g_a, 630);
    CloseWindow(g_win);
    g_win = NULL;
    ShowTitle(g_a, TRUE);
    ScreenToFront(g_a);

    P_SECTION("part of the screen behind is visible");
    ScreenToFront(g_b);
    ScreenToFront(g_a);
    MoveScreen(g_a, 0, 40);
    Delay(5);
    state("moved");
    click(g_b, 630);
    click(g_b, 630);
    ScreenToFront(g_a);
    click(g_a, 630);

    MoveScreen(g_a, 0, -40);
    Delay(5);
    holding();

    P_SECTION("a quiet screen");
    CloseScreen(g_a);
    g_a = screen("A", SA_Quiet, TRUE);
    click(g_a, 630);

    CloseScreen(g_a);
    CloseScreen(g_b);
    UnlockPubScreen(NULL, g_wb);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
