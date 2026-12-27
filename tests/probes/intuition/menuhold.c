/*
 * Probe: what waits while the menus are shown.  Another task draws, opens,
 * moves and closes windows; which of that is done before the menu button is
 * released, and what is on the screen afterwards?  Not told here is when
 * MoveWindow() and WindowToFront() return (3.1 leaves them to input.device and
 * returns at once, lxa waits) and OpenWindow() and CloseWindow() on another
 * screen (3.1 waits, lxa does not): roadmap, Phase 256.
 */
#include <graphics/gfxmacros.h>
#include <dos/dostags.h>
#include <devices/conunit.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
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
#include <stdio.h>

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

struct Library *GfxBase, *LayersBase;
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <inline/graphics.h>
#include <inline/layers.h>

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

static struct Screen *g_s2;
static struct Window *g_w, *g_far, *g_new;      /* beside the menus, on another screen, of the worker */
static struct IOStdReq *g_con;
static volatile int g_job, g_done;
static volatile LONG g_result;

static void fill(struct RastPort *rp, int pen)
{
    SetAPen(rp, pen);
    RectFill(rp, 0, 0, 99, 39);
}

static struct Window *simple(struct Screen *s, WORD x, WORD y)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, x, WA_Top, y, WA_Width, 100, WA_Height, 40,
                          WA_Borderless, TRUE, TAG_END);
}

static void work(int job)
{
    static struct IntuiText text = { 1, 0, JAM1, 0, 0, NULL, (UBYTE *)"Text", NULL };

    switch (job) {
    case 0: fill(g_w->RPort, 2); break;
    case 1: g_result = ReadPixel(g_w->RPort, 5, 5); break;
    case 2: PrintIText(g_w->RPort, &text, 10, 10); break;
    case 3: ScrollRaster(g_w->RPort, 0, 1, 0, 0, 99, 39); break;
    case 4: g_new = simple(g_s, 450, 0); fill(g_new->RPort, 2); break;
    case 5: MoveWindow(g_new, 0, 20); break;
    case 6: WindowToFront(g_w); break;
    case 7: SetWindowTitles(g_w, (UBYTE *)"Title", (UBYTE *)-1); break;
    case 8: CloseWindow(g_new); break;
    case 9: fill(g_far->RPort, 2); break;
    case 10: g_new = simple(g_s2, 450, 60); break;
    case 11: CloseWindow(g_new); break;
    case 12: SetAPen(&g_s->RastPort, 1); g_result = WritePixel(&g_s->RastPort, 630, 200); break;
    case 13: g_result = AttemptLockLayerRom(g_w->WLayer); if (g_result) UnlockLayerRom(g_w->WLayer); break;
    case 14: LockLayerInfo(&g_s->LayerInfo); UnlockLayerInfo(&g_s->LayerInfo); break;
    case 15: g_result = WhichLayer(&g_s->LayerInfo, 330, 20) == g_w->WLayer; break;
    case 16: UnlockIBase(LockIBase(0)); break;
    case 17: ActivateWindow(g_w); break;
    case 18: g_con->io_Command = CMD_WRITE; g_con->io_Data = "Console"; g_con->io_Length = 7;
             DoIO((struct IORequest *)g_con); break;
    case 19: OffGadget((struct Gadget *)g_w->UserData, g_w, NULL); break;
    case 20: UnlockPubScreen(NULL, LockPubScreen(NULL)); break;
    case 21: ModifyIDCMP(g_w, IDCMP_RAWKEY); break;
    case 22: ScreenToBack(g_s2); break;
    }
}

static const char *const g_names[] = {
    "RectFill", "ReadPixel", "PrintIText", "ScrollRaster", "OpenWindow", "MoveWindow", "WindowToFront",
    "SetWindowTitles", "CloseWindow", "RectFill, other screen", "OpenWindow, other screen",
    "CloseWindow, other screen", "WritePixel, screen", "AttemptLockLayerRom", "LockLayerInfo", "WhichLayer",
    "LockIBase", "ActivateWindow", "console write", "OffGadget", "LockPubScreen", "ModifyIDCMP", "ScreenToBack"
};
#define JOBS ((int)(sizeof(g_names) / sizeof(g_names[0])))

static void worker(void)
{
    int job = 0;
    struct MsgPort *port = CreateMsgPort();

    g_con = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    g_con->io_Data = g_w;
    g_con->io_Length = sizeof(struct Window);
    g_result = OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)g_con, 0);
    g_done = 1;
    while (job < JOBS) {
        while (g_job != job + 1)
            Delay(1);
        work(job++);
        g_done = job + 1;
    }
    while (g_job != JOBS + 1)
        Delay(1);
    CloseDevice((struct IORequest *)g_con);
    DeleteIORequest((struct IORequest *)g_con);
    DeleteMsgPort(port);
    g_done = -1;
}

static struct Gadget g_gad = { NULL, 60, 25, 30, 10, GFLG_GADGHCOMP, 0, GTYP_BOOLGADGET };

int main(void)
{
    struct RastPort *srp;
    int i;

    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!setup() || !LayersBase)
        return 20;
    P_LONG("jobs", JOBS);
    srp = &g_s->RastPort;
    g_s2 = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Behind, TRUE,
                          TAG_END);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                         WA_Activate, TRUE, WA_IDCMP, IDCMP_MENUPICK, TAG_END);
    g_w = simple(g_s, 300, 0);
    g_w->UserData = (BYTE *)&g_gad;
    AddGadget(g_w, &g_gad, 0);
    g_far = simple(g_s2, 300, 0);
    SetMenuStrip(g_a, &g_menu);
    fill(g_w->RPort, 3);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, 60, 100);
    Delay(5);
    finish_events();
    CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, NP_Name, (ULONG)"probe worker", TAG_END);
    while (g_done != 1)
        Delay(1);
    P_LONG("console.device", g_result);

    for (i = 0; i < JOBS; i++) {
        LONG at_once, res;

        g_result = -99;
        down();
        Delay(8);
        if (!(g_a->Flags & WFLG_MENUSTATE))
            printf("no menus\n");
        g_job = i + 1;
        Delay(12);
        at_once = g_done == i + 2;
        res = g_result;
        up();
        Delay(12);
        finish_events();
        printf("%s: %s, result %ld", g_names[i],
               i == 5 || i == 6 || i == 10 || i == 11 ? "done" : at_once ? "at once" : "waits", (long)res);
        if (g_done != i + 2)
            printf(", not even afterwards");
        printf(", then %ld; pixels %ld %ld %ld %ld\n", (long)g_result, (long)ReadPixel(srp, 320, 5),
               (long)ReadPixel(srp, 320, 30), (long)ReadPixel(srp, 470, 5), (long)ReadPixel(srp, 470, 30));
        if (g_a != (struct Window *)((struct IntuitionBase *)IntuitionBase)->ActiveWindow) {
            printf("the active window is another one\n");
            ActivateWindow(g_a);
            Delay(5);
        }
    }
    g_job = JOBS + 1;
    while (g_done != -1)
        Delay(1);
    Delay(5);
    ClearMenuStrip(g_a);
    CloseWindow(g_far);
    CloseWindow(g_w);
    CloseWindow(g_a);
    CloseScreen(g_s2);
    cleanup();
    CloseLibrary(LayersBase);
    return 0;
}
