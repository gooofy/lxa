/*
 * drag_write - a program with a read pending on its console refreshes its
 * other window and reports to the console in between, while the user drags
 * that window over the console (console_gtest does).
 *
 * The program holds a window's layer while it waits for the console unit;
 * input.device's task serves the unit and moves the window.  Neither may wait
 * for the other: a deadlock ends in the test's timeout.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <intuition/intuition.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;

static struct Window *open_window(const char *title, WORD x, WORD y, WORD width, WORD height,
                                  ULONG flags, ULONG idcmp)
{
    struct NewWindow nw = { 0, 0, 0, 0, 0, 1, 0, 0,
                            NULL, NULL, NULL, NULL, NULL, 40, 30, 640, 256, WBENCHSCREEN };

    nw.LeftEdge = x;
    nw.TopEdge = y;
    nw.Width = width;
    nw.Height = height;
    nw.Flags = WFLG_SIMPLE_REFRESH | flags;
    nw.IDCMPFlags = idcmp;
    nw.Title = (UBYTE *)title;
    return OpenWindow(&nw);
}

int main(void)
{
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    struct IOStdReq *rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    struct Window *con, *p;
    struct Message *msg;
    struct MsgPort *port;
    WORD left, top;
    BOOL moved = FALSE;
    char got[8];
    int i;

    con = open_window("Console", 20, 20, 300, 80, WFLG_ACTIVATE, 0);
    p = open_window("Drag", 40, 60, 200, 60, WFLG_DRAGBAR | WFLG_DEPTHGADGET, IDCMP_REFRESHWINDOW);
    if (!io || !rd || !con || !p)
        return 20;
    Delay(10);
    io->io_Data = con;
    io->io_Length = sizeof(*con);
    if (OpenDevice((STRPTR)"console.device", 1, (struct IORequest *)io, 0))
        return 20;
    port = rd->io_Message.mn_ReplyPort;
    *rd = *io;
    rd->io_Message.mn_ReplyPort = port;
    rd->io_Command = CMD_READ;
    rd->io_Data = got;
    rd->io_Length = 1;
    SendIO((struct IORequest *)rd);

    left = p->LeftEdge;
    top = p->TopEdge;
    Write(Output(), (APTR)"ready\n", 6);
    for (i = 0; i < 150; i++) {
        while ((msg = GetMsg(p->UserPort)))
            ReplyMsg(msg);
        BeginRefresh(p);
        SetAPen(p->RPort, 3);
        RectFill(p->RPort, 10, 20, 150, 50);
        Delay(2);
        io->io_Command = CMD_WRITE;
        io->io_Data = "E";
        io->io_Length = 1;
        DoIO((struct IORequest *)io);
        EndRefresh(p, TRUE);
        if (p->LeftEdge != left || p->TopEdge != top)
            moved = TRUE;
        if (CheckIO((struct IORequest *)rd)) {
            WaitIO((struct IORequest *)rd);
            SendIO((struct IORequest *)rd);
        }
        Delay(1);
    }

    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);
    CloseDevice((struct IORequest *)io);
    CloseWindow(p);
    CloseWindow(con);
    Printf((STRPTR)(moved ? "PASS\n" : "FAIL: the window was not dragged\n"));
    return moved ? 0 : 20;
}
