/*
 * Probe: a window that covers a part of the screen's title bar is there again
 * when the menus close: also when another window's menus were shown, and with
 * a new screen title.
 * rdd: original look (prints the title bar with its gadget, pixel by pixel)
 * rdd: the look is in \d+:\d( \d+:\d)*$
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <graphics/rastport.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <inline/graphics.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
struct GfxBase *GfxBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_s;
static UWORD g_pens[] = { (UWORD)~0 };

static struct MenuItem g_item = { NULL, 0, 0, 80, 10, ITEMENABLED | HIGHCOMP | ITEMTEXT, 0, NULL };
static struct IntuiText g_text = { 0, 1, JAM1, 0, 0, NULL, (UBYTE *)"Item", NULL };
static struct Menu g_menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &g_item };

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
    Delay(3);
}

static void point(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

/* the pens of a row of the screen */
static void row(const char *label, WORD y)
{
    WORD x, from = 0, pen = -1;

    probe_s(label);
    for (x = 0; x <= 640; x++) {
        WORD p = x < 640 ? (WORD)ReadPixel(&g_s->RastPort, x, y) : -1;

        if (p != pen) {
            if (pen >= 0) {
                probe_ch(' ');
                probe_dec(from);
                probe_ch(':');
                probe_dec(pen);
            }
            pen = p;
            from = x;
        }
    }
    probe_ch('\n');
}

static void rows(const char *name)
{
    P_SECTION(name);
    row("0:", 0);
    row("5:", 5);
    row("10:", 10);
    row("15:", 15);
}

int main(void)
{
    struct MsgPort *port;
    struct Window *w, *over;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    port = CreateMsgPort();
    g_ireq = (struct IOStdReq *)CreateIORequest(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_ireq, 0))
        return 0;
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000,
                         SA_Title, (ULONG)"Probe", SA_Pens, (ULONG)g_pens, TAG_END);
    if (!g_s)
        return 0;
    g_item.ItemFill = (APTR)&g_text;
    over = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 400, WA_Top, 0, WA_Width, 100,
                          WA_Height, 60, WA_Title, (ULONG)"Over", WA_DragBar, TRUE, TAG_END);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 80, WA_Width, 200,
                       WA_Height, 60, WA_Title, (ULONG)"Menus", WA_DragBar, TRUE, WA_Activate, TRUE,
                       WA_IDCMP, IDCMP_MENUPICK, TAG_END);
    if (!over || !w)
        return 0;
    SetMenuStrip(w, &g_menu);
    Delay(10);
    rows("before");
    point(300, 5);
    event(IECLASS_RAWMOUSE, 0, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, NULL);
    rows("the menu bar");
    event(IECLASS_RAWMOUSE, 0, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    rows("closed");
    event(IECLASS_RAWMOUSE, 0, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, NULL);
    point(20, 5);
    point(20, 16);
    event(IECLASS_RAWMOUSE, 0, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    rows("an item picked");
    SetWindowTitles(w, (STRPTR)-1, (STRPTR)"Another title");
    Delay(5);
    rows("another title");
    ClearMenuStrip(w);
    CloseWindow(w);
    CloseWindow(over);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_ireq);
    DeleteIORequest((struct IORequest *)g_ireq);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
