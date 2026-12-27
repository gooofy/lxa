/*
 * Probe: a program draws in its console window by itself.  That stays when a
 * read is sent, or the window is sized, while another task holds the layer.
 */
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <clib/layers_protos.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include "conmap.h"
#include <inline/dos.h>
#include <inline/layers.h>
#include "probe.h"
#include <stdio.h>

struct Library *LayersBase;

static volatile int g_step, g_busy;
static struct IOStdReq *rd;
static char buf[4];

/* holds the layer from step 1 to 2 */
static void holder(void)
{
    LockLayer(0, w->WLayer);
    g_step = 1;
    while (g_step == 1)
        Delay(1);
    Delay(8);
    UnlockLayer(w->WLayer);
    g_step = 3;
}

static void writer(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq r = *io;

    r.io_Message.mn_ReplyPort = port;
    r.io_Command = CMD_WRITE;
    r.io_Data = (APTR)"E";
    r.io_Length = 1;
    DoIO((struct IORequest *)&r);
    DeleteMsgPort(port);
    g_busy = 0;
}

static void sizer(void)
{
    SizeWindow(w, -8, 0);
}

static void key(void)
{
    static struct InputEvent ie;
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *r = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));

    if (!OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)r, 0)) {
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_Code = 0x20;
        r->io_Command = IND_WRITEEVENT;
        r->io_Data = (APTR)&ie;
        r->io_Length = sizeof(ie);
        DoIO((struct IORequest *)r);
        ie.ie_Code |= IECODE_UP_PREFIX;
        DoIO((struct IORequest *)r);
        CloseDevice((struct IORequest *)r);
    }
    DeleteIORequest((struct IORequest *)r);
    DeleteMsgPort(port);
}

static void hold(void)
{
    g_step = 0;
    CreateNewProcTags(NP_Entry, (ULONG)holder, NP_StackSize, 8192, TAG_END);
    while (g_step != 1)
        Delay(1);
}

static void free_it(void)
{
    g_step = 2;
    while (g_step != 3)
        Delay(1);
    Delay(10);
}

static void look(const char *what)
{
    printf("%s: own", what);
    P_LONG(" pixels", ReadPixel(w->RPort, 60, 40));
    con_state("text");
}

int main(void)
{
    LayersBase = OpenLibrary("layers.library", 37);
    if (!cm_init() || !LayersBase)
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 120, WA_Height, 60, WA_Title, (ULONG)"C",
                       WA_Activate, TRUE, WA_SizeGadget, TRUE, WA_MinWidth, 60, WA_MinHeight, 40, TAG_END);
    if (!w || !con_open())
        return 20;
    rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    rd->io_Device = io->io_Device;
    rd->io_Unit = io->io_Unit;
    con("HEHE\n");
    SetAPen(w->RPort, 3);
    RectFill(w->RPort, 50, 35, 70, 45);
    Delay(5);
    look("before");

    hold();
    rd->io_Command = CMD_READ;
    rd->io_Data = (APTR)buf;
    rd->io_Length = 1;
    SendIO((struct IORequest *)rd);
    Delay(5);
    free_it();
    look("a read is sent");

    hold();
    key();
    Delay(5);
    P_LONG("answered", CheckIO((struct IORequest *)rd) != NULL);
    free_it();
    WaitIO((struct IORequest *)rd);
    look("a key comes");

    hold();
    g_busy = 1;
    CreateNewProcTags(NP_Entry, (ULONG)writer, NP_StackSize, 8192, TAG_END);
    Delay(3);
    CreateNewProcTags(NP_Entry, (ULONG)sizer, NP_StackSize, 8192, TAG_END);
    Delay(5);
    P_LONG("the write waits", g_busy);
    free_it();
    while (g_busy)
        Delay(1);
    Delay(10);
    look("sized while a write waits");

    con_close();
    CloseWindow(w);
    DeleteMsgPort(rd->io_Message.mn_ReplyPort);
    DeleteIORequest((struct IORequest *)rd);
    cm_exit();
    CloseLibrary(LayersBase);
    return 0;
}
