/*
 * Disturb MOUSE|WINDOW <times> <command>: runs the command and returns its return
 * code.  Meanwhile, when a window on a custom screen is the active one, another
 * process moves the mouse or activates another window, once a frame and that often.
 * Returns NEVER when that moment did not come.
 * For tests of what programs do then.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static struct Task *g_main;
static BOOL g_mouse;
static LONG g_times;
static BOOL g_came;

#define NEVER 99
static volatile BOOL g_stop;

static struct IOStdReq *g_io;

static void move_mouse(WORD x)
{
    static struct InputEvent event;

    event.ie_Class = IECLASS_RAWMOUSE;
    event.ie_Code = IECODE_NOBUTTON;
    event.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    event.ie_X = event.ie_Y = x;
    g_io->io_Command = IND_WRITEEVENT;
    g_io->io_Data = &event;
    g_io->io_Length = sizeof(event);
    DoIO((struct IORequest *)g_io);
}

/* a window that is active on a custom screen, if there is one */
static struct Window *victim(void)
{
    struct Window *w;

    Forbid();
    w = IntuitionBase->ActiveWindow;
    if (w && (w->WScreen->Flags & SCREENTYPE) != CUSTOMSCREEN)
        w = NULL;
    Permit();
    return w;
}

static void disturber(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct Window *other = OpenWindowTags(NULL, WA_Width, 100, WA_Height, 30, WA_Top, 100, WA_Activate, FALSE, TAG_END);

    g_io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    if (other && g_io && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_io, 0)) {
        while (!g_stop && g_times > 0) {
            WaitTOF();
            if (!victim())
                continue;
            g_times--;
            g_came = TRUE;
            if (g_mouse)
                move_mouse(g_times & 1 ? 3 : -3);
            else
                ActivateWindow(other);
        }
        CloseDevice((struct IORequest *)g_io);
    }
    if (other)
        CloseWindow(other);
    DeleteIORequest((struct IORequest *)g_io);
    DeleteMsgPort(port);
    Forbid();                   /* until this process is gone */
    Signal(g_main, SIGBREAKF_CTRL_F);
}

int main(int argc, char **argv)
{
    static char command[256];
    LONG code = 20;
    int i;

    if (argc < 4)
        return 0;
    g_mouse = argv[1][0] == 'M';
    g_times = atoi(argv[2]);
    for (i = 3; i < argc; i++) {
        strncat(command, argv[i], sizeof(command) - strlen(command) - 2);
        strcat(command, " ");
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    g_main = FindTask(NULL);
    SetSignal(0, SIGBREAKF_CTRL_F);
    if (IntuitionBase && GfxBase
        && CreateNewProcTags(NP_Entry, (ULONG)disturber, NP_Priority, 10, NP_StackSize, 8192, TAG_END)) {
        code = SystemTagList((STRPTR)command, NULL);
        g_stop = TRUE;
        Wait(SIGBREAKF_CTRL_F);
        if (!g_came)
            code = NEVER;
    }
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return code;
}
