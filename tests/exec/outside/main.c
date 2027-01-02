/*
 * Outside FILE ... : opens lxa's libraries and devices, whose files are named, and calls
 * the reserved vector of the libraries.  On lxa all of them open; on another system those
 * that are nothing without lxa refuse, and no other makes a call to lxa's host, which is
 * an illegal instruction there (tests/rdd/test_disklibs.py).
 *
 * Outside USERDATA gives input.device's task a tc_UserData for good, as another Kickstart
 * may have one: it tells nothing about what the task does.
 *
 * Outside WAITS loads commodities.library while an input handler of somebody waits, before
 * and directly after the library's own command to input.device.  Asked to go while the
 * handler waits, the library stays, and the caller does not wait; afterwards it goes.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/libraries.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>
#include "../../probes/exec/subtask.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static LONG reserved(struct Library *library)
{
    register struct Library *a6 __asm("a6") = library;
    register LONG d0 __asm("d0");

    __asm__ volatile("jsr -24(a6)" : "=r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return d0;
}

/* the handler waits at each event that has this address */
static char g_mark;
static struct Task *volatile g_input;
static volatile LONG g_waiting, g_opened;
static struct Library *volatile g_library;

__attribute__((used)) static struct InputEvent *waits_c(struct InputEvent *events)
{
    struct InputEvent *ie;

    for (ie = events; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_NULL && ie->ie_EventAddress == (APTR)&g_mark) {
            g_input = FindTask(NULL);
            g_waiting++;
            Wait(SIGBREAKF_CTRL_E);
        }
    return events;
}

struct InputEvent *waits(void);
__asm__("\t.text\n\t.even\n"
        "_waits:\n\t"
        "movem.l d2-d7/a2-a6,-(sp)\n\t"
        "move.l a0,-(sp)\n\t"
        "jsr _waits_c\n\t"
        "addq.l #4,sp\n\t"
        "movem.l (sp)+,d2-d7/a2-a6\n\t"
        "rts\n");

static void opener(void)
{
    g_library = OpenLibrary((STRPTR)"commodities.library", 0);
    g_opened = 1;
    Wait(0);
}

static void say(const char *what, LONG value)
{
    ULONG args[2];

    args[0] = (ULONG)what;
    args[1] = value;
    VPrintf((STRPTR)"%s: %ld\n", args);
    Flush(Output());
}

/* -> does the library stay when it is asked to go? */
static BOOL asked_to_go(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);
    BOOL stays;

    if (p)
        FreeMem(p, 0x7ffffff0);
    Forbid();
    stays = FindName(&SysBase->LibList, (STRPTR)"commodities.library") != NULL;
    Permit();
    return stays;
}

static LONG frames_until(volatile LONG *what, LONG value)
{
    LONG i;

    for (i = 0; i < 250 && *what < value; i++)
        Delay(1);
    return *what;
}

static int waiting_handler(struct MsgPort *port, struct IOStdReq *io)
{
    static struct Interrupt handler;
    static struct InputEvent event[2];
    static struct IOStdReq write[2];
    LONG i, asked;

    if (asked_to_go() || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0))
        return 20;
    handler.is_Node.ln_Type = NT_INTERRUPT;
    handler.is_Node.ln_Pri = 60;
    handler.is_Node.ln_Name = (char *)"waits";
    handler.is_Code = (VOID (*)())waits;
    io->io_Command = IND_ADDHANDLER;
    io->io_Data = &handler;
    DoIO((struct IORequest *)io);
    for (i = 0; i < 2; i++) {
        event[i].ie_Class = IECLASS_NULL;
        event[i].ie_EventAddress = (APTR)&g_mark;
        write[i] = *io;
        write[i].io_Message.mn_ReplyPort = port;
        write[i].io_Command = IND_WRITEEVENT;
        write[i].io_Data = &event[i];
        write[i].io_Length = sizeof(event[i]);
        write[i].io_Flags = 0;
    }
    SendIO((struct IORequest *)&write[0]);
    say("handler waits", frames_until(&g_waiting, 1));
    start_task("opener", opener, 0);
    Delay(50);
    say("library open", g_opened);          /* its command is in the queue */
    SendIO((struct IORequest *)&write[1]);
    Signal(g_input, SIGBREAKF_CTRL_E);      /* its command is done, and the handler waits again */
    say("handler waits", frames_until(&g_waiting, 2));
    say("library open", frames_until(&g_opened, 1));
    CloseLibrary(g_library);
    say("stays while the handler waits", asked_to_go());
    Signal(g_input, SIGBREAKF_CTRL_E);
    WaitIO((struct IORequest *)&write[0]);
    WaitIO((struct IORequest *)&write[1]);
    io->io_Command = IND_REMHANDLER;
    io->io_Data = &handler;
    DoIO((struct IORequest *)io);
    CloseDevice((struct IORequest *)io);
    /* 3.1's input.device waits for something else now and then */
    for (asked = 0; asked < 5; asked++) {
        Delay(7);
        if (!asked_to_go())
            break;
    }
    say("stays for ever", asked == 5);
    return 0;
}

int main(int argc, char **argv)
{
    struct MsgPort *port = CreateMsgPort();
    /* as large as any device's request */
    struct IORequest *io = CreateIORequest(port, 256);
    struct Library *library;
    LONG i;

    if (!io)
        return 20;
    if (argc == 2 && !strcmp(argv[1], "USERDATA")) {
        FindTask((STRPTR)"input.device")->tc_UserData = SysBase;
        PutStr((STRPTR)"set\n");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "WAITS"))
        return waiting_handler(port, (struct IOStdReq *)io);
    for (i = 1; i < argc; i++) {
        const char *result = "refuses";
        ULONG args[2];

        args[0] = (ULONG)argv[i];
        VPrintf((STRPTR)"%s ", args);
        Flush(Output());
        if (strstr(argv[i], ".device")) {
            if (!OpenDevice((STRPTR)argv[i], 0, io, 0)) {
                CloseDevice(io);
                result = "opens";
            }
        } else if ((library = OpenLibrary((STRPTR)argv[i], 0))) {
            result = reserved(library) ? "opens, its reserved vector returns something" : "opens";
            CloseLibrary(library);
        }
        args[0] = (ULONG)result;
        VPrintf((STRPTR)"%s\n", args);
    }
    PutStr((STRPTR)"all\n");
    DeleteIORequest(io);
    DeleteMsgPort(port);
    return 0;
}
