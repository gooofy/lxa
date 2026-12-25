/*
 * Probe (Phase 281): how the user gets at another screen: the depth gadget
 * in a screen's title bar and the left Amiga key with N and M.  KickPascal's
 * 3D demo leaves two screens open when it ends; its editor is behind them.
 *
 * Printed are the order of the screens after each step, which window is
 * active, what the windows are told and, while the gadget is held, whether
 * its picture changed.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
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
    Delay(5);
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
