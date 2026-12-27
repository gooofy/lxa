/*
 * Probe: a read for a key typed before is sent while menus lie over the
 * console's window, and a key comes for a second one.  Nothing is drawn over
 * the menus, and afterwards the window is as it should be.
 */
#include <dos/dostags.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/dos_protos.h>
#include "conmap.h"
#include <inline/dos.h>
#include "probe.h"
#include <stdio.h>

static struct Screen *s;
static struct MsgPort *port;
static struct IOStdReq *rd, *req[3];
static struct InputEvent ev[3];
static char buf[8];

static struct IntuiText text = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"Item", NULL };
static struct MenuItem item = { NULL, 0, 0, 120, 60, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &text };
static struct Menu menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &item };

static void event(int n, UBYTE class, UWORD code, UWORD qual)
{
    static struct IEPointerPixel pp;

    ev[n].ie_Class = class;
    ev[n].ie_Code = code;
    ev[n].ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = s;
        pp.iepp_Position.X = 20;
        pp.iepp_Position.Y = 4;
        ev[n].ie_SubClass = IESUBCLASS_PIXEL;
        ev[n].ie_EventAddress = (APTR)&pp;
    }
    req[n]->io_Command = IND_WRITEEVENT;
    req[n]->io_Data = &ev[n];
    req[n]->io_Length = sizeof(ev[n]);
    SendIO((struct IORequest *)req[n]);
}

/* the part of the screen that the menu covers */
static ULONG sum(void)
{
    ULONG v = 0;
    WORD x, y;

    for (y = 14; y < 60; y++)
        for (x = 2; x < 100; x++)
            v = v * 33 + ReadPixel(&s->RastPort, x, y);
    return v;
}

int main(void)
{
    ULONG shown;
    int i;

    if (!cm_init())
        return 20;
    port = CreateMsgPort();
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 0, WA_Top, 14, WA_Width, 120, WA_Height, 60,
                       WA_Activate, TRUE, WA_IDCMP, IDCMP_MENUPICK, TAG_END);
    if (!port || !s || !w || !con_open())
        return 20;
    for (i = 0; i < 3; i++)
        req[i] = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)req[0], 0))
        return 20;
    for (i = 1; i < 3; i++) {
        req[i]->io_Device = req[0]->io_Device;
        req[i]->io_Unit = req[0]->io_Unit;
    }
    rd = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    rd->io_Device = io->io_Device;
    rd->io_Unit = io->io_Unit;
    con("HEHE\n");
    SetMenuStrip(w, &menu);
    event(0, IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0);
    Delay(5);
    WaitIO((struct IORequest *)req[0]);
    event(0, IECLASS_RAWKEY, 0x20, 0);
    Delay(5);
    WaitIO((struct IORequest *)req[0]);
    con_state("before");

    event(0, IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON);
    Delay(10);
    P_LONG("menus", (w->Flags & WFLG_MENUSTATE) != 0);
    shown = sum();
    for (i = 0; i < 2; i++) {
        rd->io_Command = CMD_READ;
        rd->io_Data = (APTR)buf;
        rd->io_Length = 1;
        SendIO((struct IORequest *)rd);
        Delay(10);
        P_LONG("a read is answered", CheckIO((struct IORequest *)rd) != NULL);
        P_LONG("the menu is as it was", sum() == shown);
        if (!i)
            WaitIO((struct IORequest *)rd);
    }
    event(1, IECLASS_RAWKEY, 0x20, IEQUALIFIER_RBUTTON);
    Delay(10);
    P_LONG("answered", CheckIO((struct IORequest *)rd) != NULL);
    P_LONG("the menu is as it was", sum() == shown);
    event(2, IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE);
    Delay(10);
    P_LONG("menus", (w->Flags & WFLG_MENUSTATE) != 0);
    for (i = 0; i < 3; i++)
        WaitIO((struct IORequest *)req[i]);
    P_LONG("answered", CheckIO((struct IORequest *)rd) != NULL);
    con_state("after");
    con("H");
    con_state("written");

    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);
    ClearMenuStrip(w);
    con_close();
    CloseWindow(w);
    CloseScreen(s);
    CloseDevice((struct IORequest *)req[0]);
    for (i = 0; i < 3; i++)
        DeleteIORequest((struct IORequest *)req[i]);
    DeleteIORequest((struct IORequest *)rd);
    DeleteMsgPort(port);
    cm_exit();
    return 0;
}
