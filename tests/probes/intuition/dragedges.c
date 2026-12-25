/*
 * Probe (Phase 281): a window dragged and sized with the mouse against the
 * edges of its screen: where it ends when the pointer goes further, in one move
 * and in many, and whether it comes back with the pointer or later; the menu
 * button at the edge; windows as large as the screen; other sizes of screens; a
 * screen partly behind another.  "pointer": 3.1 stops it with the window.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct IOStdReq *g_inp;
static struct Screen *g_s;
static struct Window *g_w;
static WORD g_x, g_y;           /* the pointer */

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS)
    {
        pp.iepp_Screen = g_s;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    else
    {
        ie.ie_X = x;
        ie.ie_Y = y;
    }
    g_inp->io_Command = IND_WRITEEVENT;
    g_inp->io_Data = (APTR)&ie;
    g_inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_inp);
}

static void button(UWORD code)
{
    event(IECLASS_RAWMOUSE, code, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    Delay(2);
}

/* to x, y in n moves, but no more than 100 pixels off the screen (3.1's own
 * units overflow somewhere above 1500) */
static void go(WORD x, WORD y, WORD n)
{
    WORD x0 = g_x, y0 = g_y, i;

    x = x < -100 ? -100 : x > g_s->Width + 100 ? g_s->Width + 100 : x;
    y = y < -100 ? -100 : y > g_s->Height + 100 ? g_s->Height + 100 : y;

    for (i = 1; i <= n; i++)
        event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0,
              x0 + (WORD)((LONG)(x - x0) * i / n), y0 + (WORD)((LONG)(y - y0) * i / n));
    g_x = x;
    g_y = y;
}

/* (3.1 moves and sizes a window a little later) */
static void box(void)
{
    Delay(5);
    ps_box(g_w->LeftEdge, g_w->TopEdge, g_w->Width, g_w->Height);
}

static void place(WORD x, WORD y, WORD w, WORD h)
{
    ChangeWindowBox(g_w, x, y, w, h);
    Delay(5);
}

/* press at the drag bar or the sizing gadget, by (dx, dy) in n moves, by
 * (bx, by) more in n moves, release; the window's box */
static void pull(const char *label, BOOL size, WORD dx, WORD dy, WORD bx, WORD by, WORD n)
{
    WORD x = g_w->LeftEdge + (size ? g_w->Width - 6 : g_w->Width / 2);
    WORD y = g_w->TopEdge + (size ? g_w->Height - 4 : 4);

    probe_s(label); probe_ch(':');
    go(x, y, 1);
    button(IECODE_LBUTTON);
    go(x + dx, y + dy, n);
    if (bx || by)
        go(x + dx + bx, y + dy + by, n);
    ps_kv("pointer", g_s->MouseX); ps_kv("", g_s->MouseY);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    box();
    probe_ch('\n');
}

static void menu(const char *label, BOOL size, WORD dx, WORD dy)
{
    WORD x = g_w->LeftEdge + (size ? g_w->Width - 6 : g_w->Width / 2);
    WORD y = g_w->TopEdge + (size ? g_w->Height - 4 : 4);

    probe_s(label); probe_ch(':');
    go(x, y, 1);
    button(IECODE_LBUTTON);
    go(x + dx, y + dy, 4);
    button(IECODE_RBUTTON);
    box();
    button(IECODE_RBUTTON | IECODE_UP_PREFIX);
    go(x + dx / 2, y + dy / 2, 1);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    box();
    probe_ch('\n');
}

/* the mouse's own events: n moves by dx, then m back by the same */
static void relative(const char *label, BOOL size, WORD dx, WORD n, WORD m)
{
    WORD x = g_w->LeftEdge + (size ? g_w->Width - 6 : g_w->Width / 2);
    WORD y = g_w->TopEdge + (size ? g_w->Height - 4 : 4);

    probe_s(label); probe_ch(':');
    go(x, y, 1);
    button(IECODE_LBUTTON);
    while (n--)
        event(IECLASS_RAWMOUSE, IECODE_NOBUTTON, IEQUALIFIER_RELATIVEMOUSE, dx, 0);
    ps_kv("pointer", g_s->MouseX); ps_kv("", g_s->MouseY);
    while (m--)
        event(IECLASS_RAWMOUSE, IECODE_NOBUTTON, IEQUALIFIER_RELATIVEMOUSE, -dx, 0);
    ps_kv("back", g_s->MouseX); ps_kv("", g_s->MouseY);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    box();
    probe_ch('\n');
}

/* a w x h window in the middle of the screen; full: every case */
static void run(const char *name, WORD w, WORD h, WORD maxw, WORD maxh, BOOL full)
{
    WORD sw = g_s->Width, sh = g_s->Height, x = (sw - w) / 2, y = (sh - h) / 2, n;

    probe_s("window "); probe_s(name); probe_ch(':');
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                         WA_Title, (ULONG)"W", WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
                         WA_SizeGadget, TRUE, WA_MinWidth, 80, WA_MinHeight, 30, WA_MaxWidth, maxw,
                         WA_MaxHeight, maxh, WA_Activate, TRUE, TAG_END);
    if (!g_w)
    {
        probe_s(" none\n");
        return;
    }
    box();
    probe_ch('\n');
    for (n = 1; n <= (full ? 16 : 1); n += 15)
    {
        if (n > 1)
            probe_s(" in many moves\n");
        pull("  left and up", FALSE, -sw, -sh, 0, 0, n);
        pull("  right and down from there", FALSE, 2 * sw, 2 * sh, 0, 0, n);
        place(x, y, w, h);
        pull("  size, right and down", TRUE, sw, sh, 0, 0, n);
        place(x, y, w, h);
        pull("  size, left and up", TRUE, -sw, -sh, 0, 0, n);
        place(x, y, w, h);
        if (!full)
            break;
        pull("  left", FALSE, -sw, 0, 0, 0, n);
        place(x, y, w, h);
        pull("  right", FALSE, sw, 0, 0, 0, n);
        place(x, y, w, h);
        pull("  up", FALSE, 0, -sh, 0, 0, n);
        place(x, y, w, h);
        pull("  down", FALSE, 0, sh, 0, 0, n);
        place(x, y, w, h);
        /* the pointer goes 40 or 20 past the place where the window stops */
        pull("  past the left, 25 back", FALSE, -x - 40, 0, 25, 0, n);
        place(x, y, w, h);
        pull("  60 back", FALSE, -x - 40, 0, 60, 0, n);
        place(x, y, w, h);
        pull("  past the right, 60 back", FALSE, x + 40, 0, -60, 0, n);
        place(x, y, w, h);
        pull("  past the bottom, 35 back", FALSE, 0, sh - y - h + 20, 0, -35, n);
        place(x, y, w, h);
        /* below its smallest size */
        pull("  size, past the smallest, 60 back", TRUE, 80 - w - 40, 30 - h - 20, 60, 35, n);
        place(x, y, w, h);
    }
    if (full)
    {
        relative("  mouse, left", FALSE, -4, x / 4 + 10, 5);
        place(x, y, w, h);
        relative("  mouse, right", FALSE, 4, x / 4 + 10, 5);
        place(x, y, w, h);
        relative("  mouse, size, right", TRUE, 4, x / 4 + 10, 5);
        place(x, y, w, h);
        relative("  mouse, size, left", TRUE, -4, w / 4, 5);
        place(x, y, w, h);
        menu("  menu button, right and down", FALSE, sw, sh);
        place(x, y, w, h);
        menu("  menu button, sizing", TRUE, sw, sh);
    }
    CloseWindow(g_w);
}

static void screen(const char *name, ULONG mode, WORD w, WORD h, BOOL full)
{
    P_SECTION(name);
    g_s = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, w, SA_Height, h, SA_Depth, 2, SA_AutoScroll, TRUE,
                         SA_Title, (ULONG)"S", TAG_END);
    if (!g_s)
        return;
    ps_kv("", g_s->Width); ps_kv("", g_s->Height); probe_ch('\n');
    Delay(10);
    run("half the size", w / 2, h / 2, -1, -1, full);
    run("as large as the screen", w, h, -1, -1, FALSE);
    if (full)
    {
        struct Screen *front;

        run("as wide as the screen", w, 60, -1, -1, FALSE);
        run("as high as the screen", 200, h, -1, -1, FALSE);
        run("with a maximum", 140, 60, 160, 70, FALSE);
        front = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Top, 150, SA_Depth, 2, SA_Title, (ULONG)"F", TAG_END);
        if (!front)
            return;
        probe_s("another screen in front, from line"); ps_kv("", front->TopEdge); probe_ch('\n');
        run("under it", w / 2, 40, -1, -1, FALSE);
        CloseScreen(front);
    }
    CloseScreen(g_s);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    g_inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!IntuitionBase || !g_inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_inp, 0))
        return 20;
    screen("hires", HIRES_KEY, 640, 256, TRUE);
    screen("lores", LORES_KEY, 320, 200, FALSE);
    screen("low", HIRES_KEY, 640, 120, FALSE);
    screen("larger than the display", HIRES_KEY, 800, 400, FALSE);
    CloseDevice((struct IORequest *)g_inp);
    CloseLibrary(IntuitionBase);
    return 0;
}
