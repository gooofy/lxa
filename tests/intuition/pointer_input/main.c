/*
 * Test: intuition/pointer_input
 * Tests pointer helpers, mouse queue, alerts, and beep helpers.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <graphics/gfx.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;

static void print(const char *s)
{
    BPTR out = Output();
    LONG len = 0;
    const char *p = s;

    while (*p++)
        len++;

    Write(out, (CONST APTR)s, len);
}

static UWORD busy_pointer[] = {         /* a box with a cross in it, 16 x 16 */
    0x0000, 0x0000,
    0xffff, 0xffff,
    0x8001, 0xffff,
    0xa005, 0xdffb,
    0x9009, 0xeff7,
    0x8811, 0xf7ef,
    0x8421, 0xfbdf,
    0x8241, 0xfdbf,
    0x8181, 0xfe7f,
    0x8181, 0xfe7f,
    0x8241, 0xfdbf,
    0x8421, 0xfbdf,
    0x8811, 0xf7ef,
    0x9009, 0xeff7,
    0xa005, 0xdffb,
    0x8001, 0xffff,
    0xffff, 0xffff,
    0x0000, 0x0000
};

static UBYTE alert_text[] = {
    0x00, 0x20, 0x10,   /* x (WORD), y (BYTE) */
    'T', 'e', 's', 't', ' ', 'a', 'l', 'e', 'r', 't', 0,
    0
};

static BOOL send_mouse_moves(int count)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = NULL;
    struct InputEvent ev;
    BOOL ok = FALSE;
    int i;

    if (!port)
        return FALSE;
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    if (io && OpenDevice((CONST_STRPTR)"input.device", 0, (struct IORequest *)io, 0) == 0) {
        ok = TRUE;
        for (i = 0; i < count; i++) {
            ev.ie_NextEvent = NULL;
            ev.ie_Class = IECLASS_RAWMOUSE;
            ev.ie_SubClass = 0;
            ev.ie_Code = IECODE_NOBUTTON;
            ev.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
            ev.ie_X = 2;
            ev.ie_Y = 1;
            ev.ie_TimeStamp.tv_secs = 0;
            ev.ie_TimeStamp.tv_micro = 0;
            io->io_Command = IND_WRITEEVENT;
            io->io_Data = (APTR)&ev;
            io->io_Length = sizeof(ev);
            io->io_Flags = 0;
            if (DoIO((struct IORequest *)io) != 0)
                ok = FALSE;
        }
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return ok;
}

int main(void)
{
    struct NewScreen ns;
    struct NewWindow nw;
    struct Screen *screen;
    struct Window *window;
    struct IntuiMessage *first_move;
    struct IntuiMessage *second_move;
    struct IntuiMessage *msg;
    ULONG secs1, micros1, secs2, micros2;
    LONG old_queue;
    BOOL alert_result;
    int i;
    int errors = 0;

    print("Testing pointer/input Intuition helpers...\n\n");

    ns.LeftEdge = 0;
    ns.TopEdge = 0;
    ns.Width = 320;
    ns.Height = 200;
    ns.Depth = 2;
    ns.DetailPen = 0;
    ns.BlockPen = 1;
    ns.ViewModes = 0;
    ns.Type = CUSTOMSCREEN;
    ns.Font = NULL;
    ns.DefaultTitle = (UBYTE *)"Pointer Input";
    ns.Gadgets = NULL;
    ns.CustomBitMap = NULL;

    screen = OpenScreen(&ns);
    if (!screen) {
        print("FAIL: Could not open screen\n");
        return 20;
    }

    nw.LeftEdge = 20;
    nw.TopEdge = 15;
    nw.Width = 220;
    nw.Height = 100;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_MOUSEMOVE | IDCMP_CLOSEWINDOW;
    nw.Flags = WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_REPORTMOUSE;
    nw.FirstGadget = NULL;
    nw.CheckMark = NULL;
    nw.Title = (UBYTE *)"Pointer Input Test";
    nw.Screen = screen;
    nw.BitMap = NULL;
    nw.MinWidth = 0;
    nw.MinHeight = 0;
    nw.MaxWidth = 0;
    nw.MaxHeight = 0;
    nw.Type = CUSTOMSCREEN;

    window = OpenWindow(&nw);
    if (!window) {
        print("FAIL: Could not open window\n");
        CloseScreen(screen);
        return 20;
    }

    print("Test 1: SetPointer() / ClearPointer()...\n");
    SetPointer(window, busy_pointer, 16, 16, -6, 0);
    if (window->Pointer == busy_pointer &&
        window->PtrHeight == 16 && window->PtrWidth == 16 &&
        window->XOffset == -6 && window->YOffset == 0) {
        print("  OK: SetPointer stores pointer metadata\n");
    } else {
        print("  FAIL: SetPointer did not store pointer metadata\n");
        errors++;
    }

    ClearPointer(window);
    if (window->Pointer == NULL &&
        window->PtrHeight == 0 && window->PtrWidth == 0 &&
        window->XOffset == 0 && window->YOffset == 0) {
        print("  OK: ClearPointer restores default pointer state\n\n");
    } else {
        print("  FAIL: ClearPointer did not restore pointer state\n\n");
        errors++;
    }

    print("Test 2: CurrentTime()...\n");
    CurrentTime(&secs1, &micros1);
    Delay(2);
    CurrentTime(&secs2, &micros2);
    if ((secs2 > secs1) || (secs2 == secs1 && micros2 >= micros1)) {
        print("  OK: CurrentTime returns monotonic snapshots\n\n");
    } else {
        print("  FAIL: CurrentTime moved backwards\n\n");
        errors++;
    }

    print("Test 3: SetMouseQueue()...\n");
    old_queue = SetMouseQueue(window, 1);
    if (old_queue == 5) {
        print("  OK: SetMouseQueue returns the default queue length\n");
    } else {
        print("  FAIL: SetMouseQueue did not return the default queue length\n");
        errors++;
    }

    /* the window must be active to receive mouse moves (asynchronous) */
    for (i = 0; i < 100 && !(window->Flags & WFLG_WINDOWACTIVE); i++)
        Delay(1);

    while ((msg = (struct IntuiMessage *)GetMsg(window->UserPort)) != NULL)
        ReplyMsg((struct Message *)msg);

    /* Feed three relative mouse moves through input.device, as a mouse
     * driver would.  With a mouse queue of 1, only one IDCMP_MOUSEMOVE may
     * be outstanding until it is replied. */
    if (!send_mouse_moves(3)) {
        print("  FAIL: could not write events to input.device\n\n");
        errors++;
    } else {
        first_move = NULL;
        for (i = 0; i < 100; i++) {
            WaitTOF();
            first_move = (struct IntuiMessage *)GetMsg(window->UserPort);
            if (first_move != NULL)
                break;
        }

        if (first_move != NULL && first_move->Class == IDCMP_MOUSEMOVE) {
            print("  OK: One mouse move message queued\n");

            for (i = 0; i < 10; i++)
                WaitTOF();

            second_move = (struct IntuiMessage *)GetMsg(window->UserPort);
            if (second_move == NULL) {
                print("  OK: SetMouseQueue limits outstanding mouse moves\n\n");
            } else {
                print("  FAIL: SetMouseQueue allowed too many mouse moves\n\n");
                ReplyMsg((struct Message *)second_move);
                errors++;
            }

            ReplyMsg((struct Message *)first_move);
        } else {
            print("  FAIL: No mouse move message was queued\n\n");
            errors++;
            if (first_move)
                ReplyMsg((struct Message *)first_move);
        }
    }

    /* DisplayAlert() blocks until the user clicks: see Tests/Intuition/DisplayAlert */
    print("Test 4: DisplayBeep() / TimedDisplayAlert()...\n");
    DisplayBeep(screen);
    DisplayBeep(NULL);
    alert_result = TimedDisplayAlert(RECOVERY_ALERT, alert_text, 20, 5);
    print(alert_result ? "  TimedDisplayAlert without a click returned TRUE\n\n"
                       : "  TimedDisplayAlert without a click returned FALSE\n\n");

    CloseWindow(window);
    CloseScreen(screen);

    if (errors == 0) {
        print("PASS: pointer_input all tests completed\n");
        return 0;
    }

    print("FAIL: pointer_input had errors\n");
    return 20;
}
