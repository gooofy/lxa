/*
 * Probe: IDCMP_MENUVERIFY.  When Intuition waits for the reply, what the
 * program can do with it (MENUCANCEL), and which messages the menu button
 * sends then (Directory Opus shows a pop-up menu of its own instead).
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
static struct IOStdReq *g_req[4];
static struct InputEvent g_ev[4];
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

static void state(void)
{
    int i;

    probe_s("  events done:");
    for (i = 0; i < g_n; i++)
        probe_s(CheckIO((struct IORequest *)g_req[i]) ? " yes" : " no");
    probe_s(g_a->Flags & WFLG_MENUSTATE ? ", menu\n" : ", no menu\n");
}

/* what has come; a MENUVERIFY is kept, if the caller wants it */
static struct IntuiMessage *messages(struct Window *w, const char *name)
{
    struct IntuiMessage *m, *kept = NULL;

    while (!kept && (m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_s("  ");
        probe_s(name);
        probe_s(m->Class == IDCMP_MENUVERIFY ? " MENUVERIFY" : m->Class == IDCMP_MENUPICK ? " MENUPICK" :
                m->Class == IDCMP_MOUSEBUTTONS ? " MOUSEBUTTONS" : m->Class == IDCMP_MOUSEMOVE ? " MOUSEMOVE" :
                m->Class == IDCMP_RAWKEY ? " RAWKEY" : m->Class == IDCMP_INACTIVEWINDOW ? " INACTIVEWINDOW" :
                m->Class == IDCMP_ACTIVEWINDOW ? " ACTIVEWINDOW" : " other");
        probe_ch(' ');
        probe_hex(m->Code, 4);
        probe_ch(' ');
        probe_dec(m->MouseX);
        probe_ch(' ');
        probe_dec(m->MouseY);
        probe_ch('\n');
        if (m->Class == IDCMP_MENUVERIFY)
            kept = m;
        else
            ReplyMsg((struct Message *)m);
    }
    return kept;
}

static void press(const char *label, WORD x, WORD y)
{
    P_SECTION(label);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
    Delay(3);
    while (messages(g_a, "A") || messages(g_b, "B"))
        ;
    finish_events();
    down();
    Delay(5);
}

/* one press and release; the answer comes late, and what follows it */
static void one(const char *label, WORD x, WORD y, UWORD code, BOOL early_up)
{
    struct IntuiMessage *m, *n;

    press(label, x, y);
    if (early_up) {
        up();
        Delay(5);
    }
    state();
    m = messages(g_a, "A");
    n = messages(g_b, "B");
    if (n) {
        ReplyMsg((struct Message *)n);
        Delay(5);
        probe_s("  B has answered\n");
        state();
    }
    if (m) {
        if (code)
            m->Code = code;
        ReplyMsg((struct Message *)m);
        Delay(5);
        probe_s("  A has answered\n");
        state();
        messages(g_a, "A");
        messages(g_b, "B");
    }
    if (!early_up) {
        up();
        Delay(5);
        probe_s("  released\n");
        state();
    }
    while ((m = messages(g_a, "A")) || (m = messages(g_b, "B"))) {
        ReplyMsg((struct Message *)m);
        Delay(5);
    }
    finish_events();
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    for (i = 0; i < 4; i++) {
        g_req[i] = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
        if (!g_req[i])
            return 0;
    }
    if (!IntuitionBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_req[0], 0))
        return 0;
    for (i = 1; i < 4; i++)
        CopyMem(&g_req[0]->io_Device, &g_req[i]->io_Device, 8);
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    if (!g_s)
        return 0;
    g_b = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 300, WA_Top, 40, WA_Width, 200, WA_Height, 80,
                         WA_DragBar, TRUE, WA_IDCMP, IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS, TAG_END);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 40, WA_Width, 200, WA_Height, 80,
                         WA_DragBar, TRUE, WA_Activate, TRUE, WA_ReportMouse, TRUE,
                         WA_IDCMP, IDCMP_MENUVERIFY | IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY, TAG_END);
    if (!g_a || !g_b)
        return 0;
    Delay(10);
    one("no menu strip", 60, 80, 0, FALSE);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~IDCMP_MENUVERIFY);
    one("no menu strip, nobody asks", 60, 80, 0, FALSE);
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_MENUVERIFY);
    SetMenuStrip(g_a, &g_menu);
    SetMenuStrip(g_b, &g_menu);
    one("answered late", 60, 80, 0, FALSE);
    one("answered late, over the menu bar", 200, 4, 0, FALSE);
    one("MENUCANCEL", 60, 80, MENUCANCEL, FALSE);
    one("MENUCANCEL, over the menu bar", 200, 4, MENUCANCEL, FALSE);
    one("MENUCANCEL, over the other window", 350, 80, MENUCANCEL, FALSE);
    one("released before the answer", 60, 80, 0, TRUE);
    one("released before MENUCANCEL", 60, 80, MENUCANCEL, TRUE);
    g_a->Flags |= WFLG_RMBTRAP;
    one("RMBTRAP", 60, 80, 0, FALSE);
    one("RMBTRAP, over the menu bar", 200, 4, 0, FALSE);
    g_a->Flags &= ~WFLG_RMBTRAP;
    ModifyIDCMP(g_b, g_b->IDCMPFlags | IDCMP_MENUVERIFY);
    one("both windows ask", 60, 80, 0, FALSE);
    one("both windows ask, MENUCANCEL", 60, 80, MENUCANCEL, FALSE);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~IDCMP_MENUVERIFY);
    one("only the other window asks", 60, 80, 0, FALSE);
    /* a key while Intuition waits */
    ModifyIDCMP(g_b, g_b->IDCMPFlags & ~IDCMP_MENUVERIFY);
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_MENUVERIFY);
    {
        struct IntuiMessage *m;

        press("a key while Intuition waits", 60, 80);
        event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
        Delay(5);
        state();
        m = messages(g_a, "A");
        if (m) {
            m->Code = MENUCANCEL;
            ReplyMsg((struct Message *)m);
        }
        Delay(5);
        state();
        up();
        Delay(5);
        messages(g_a, "A");
        finish_events();
    }
    ClearMenuStrip(g_a);
    ClearMenuStrip(g_b);
    CloseWindow(g_a);
    CloseWindow(g_b);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_req[0]);
    for (i = 0; i < 4; i++)
        DeleteIORequest((struct IORequest *)g_req[i]);
    DeleteMsgPort(port);
    CloseLibrary(IntuitionBase);
    return 0;
}
