/*
 * Probe: a window that asked for IDCMP_MENUVERIFY gives up its port while the
 * program still holds the message.  Do the menus of the window, and those of
 * another one on its screen, open afterwards?
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

static struct Screen *g_s;
static struct Window *g_a, *g_b;
static struct IOStdReq *g_req[8];
static struct InputEvent g_ev[8];
static int g_n;

static struct IntuiText g_text = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"Item", NULL };
static struct MenuItem g_item = { NULL, 0, 0, 80, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &g_text };
static struct Menu g_menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &g_item };

/* input.device may have to wait for this program: nothing waits for it here */
static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct IEPointerPixel pp;
    struct InputEvent *ie = &g_ev[g_n];

    memset(ie, 0, sizeof(*ie));
    ie->ie_Class = class;
    ie->ie_Code = code;
    ie->ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = g_s;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ie->ie_SubClass = IESUBCLASS_PIXEL;
        ie->ie_EventAddress = (APTR)&pp;
    }
    g_req[g_n]->io_Command = IND_WRITEEVENT;
    g_req[g_n]->io_Data = ie;
    g_req[g_n]->io_Length = sizeof(*ie);
    SendIO((struct IORequest *)g_req[g_n]);
    g_n++;
}

static void down(void)
{
    event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
}

static void up(void)
{
    event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}

static void finish_events(void)
{
    int i;

    for (i = 0; i < g_n; i++)
        WaitIO((struct IORequest *)g_req[i]);
    g_n = 0;
}

struct Library *GfxBase;

static BOOL setup(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!port || !IntuitionBase || !GfxBase)
        return FALSE;
    for (i = 0; i < 8; i++)
        if (!(g_req[i] = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq))))
            return FALSE;
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_req[0], 0))
        return FALSE;
    for (i = 1; i < 8; i++) {
        g_req[i]->io_Device = g_req[0]->io_Device;
        g_req[i]->io_Unit = g_req[0]->io_Unit;
    }
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    return g_s != NULL;
}

static void cleanup(void)
{
    int i;

    if (g_s)
        CloseScreen(g_s);
    if (g_req[0]) {
        CloseDevice((struct IORequest *)g_req[0]);
        for (i = 0; i < 8; i++)
            DeleteIORequest((struct IORequest *)g_req[i]);
    }
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
}

static BOOL menus(struct Window *w)
{
    BOOL open;

    down();
    Delay(10);
    open = (w->Flags & WFLG_MENUSTATE) != 0;
    up();
    Delay(5);
    finish_events();
    return open;
}

static struct Window *window(WORD x, ULONG idcmp)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, 40, WA_Width, 200,
                                      WA_Height, 80, WA_Activate, TRUE, WA_IDCMP, idcmp, TAG_END);

    SetMenuStrip(w, &g_menu);
    Delay(5);
    return w;
}

/* the menu button for a window that never answers; its message is held */
static void unanswered(struct Window *w)
{
    struct IntuiMessage *m;

    ModifyIDCMP(w, IDCMP_MENUPICK | IDCMP_MENUVERIFY);
    down();
    Delay(5);
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)) && m->Class != IDCMP_MENUVERIFY)
        ReplyMsg((struct Message *)m);
    P_LONG("the message has come", m != NULL);
    up();
    Delay(5);
    finish_events();
}

int main(void)
{
    if (!setup())
        return 20;
    g_a = window(20, IDCMP_MENUPICK);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, 60, 80);
    Delay(3);
    finish_events();
    P_LONG("menus before", menus(g_a));

    unanswered(g_a);
    ModifyIDCMP(g_a, 0);
    ModifyIDCMP(g_a, IDCMP_MENUPICK);
    P_LONG("without the port and with a new one", menus(g_a));
    P_LONG("again", menus(g_a));

    unanswered(g_a);
    ModifyIDCMP(g_a, IDCMP_MENUPICK);
    P_LONG("it does not want to be asked any more", menus(g_a));
    P_LONG("again", menus(g_a));

    g_b = window(300, IDCMP_MENUPICK);
    P_LONG("menus of another window", menus(g_b));
    unanswered(g_b);
    ActivateWindow(g_a);
    Delay(5);
    P_LONG("the other one has not answered", menus(g_a));
    ModifyIDCMP(g_b, 0);
    P_LONG("the other one has no port", menus(g_a));
    CloseWindow(g_b);
    P_LONG("the other one is closed", menus(g_a));

    ClearMenuStrip(g_a);
    CloseWindow(g_a);
    cleanup();
    return 0;
}
