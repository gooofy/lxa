/*
 * close_order - the program closes its window before the console unit.
 *
 * AmigaOS 3.1 hangs then (no reference output is possible); lxa must survive
 * and must not touch what takes the closed window's place, neither from the
 * VBlank hook nor in a command.  Also: a closed unit leaves no memory behind.
 */
#include <exec/types.h>
#include <exec/errors.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <graphics/rastport.h>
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

static int errors;

static void check(BOOL ok, const char *what)
{
    Printf((STRPTR)"%s: %s\n", (ULONG)(ok ? "OK" : "FAIL"), (ULONG)what);
    if (!ok)
        errors++;
}

static struct Window *open_window(const char *title)
{
    struct NewWindow nw = { 20, 20, 100, 50, 0, 1, 0, WFLG_ACTIVATE | WFLG_DRAGBAR,
                            NULL, NULL, NULL, NULL, NULL, 40, 30, 200, 100, WBENCHSCREEN };

    nw.Title = (UBYTE *)title;
    return OpenWindow(&nw);
}

static struct IOStdReq *request(void)
{
    return (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
}

static void drop(struct IOStdReq *io)
{
    struct MsgPort *port = io->io_Message.mn_ReplyPort;

    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
}

static void con_write(struct IOStdReq *io, const char *s)
{
    io->io_Command = CMD_WRITE;
    io->io_Data = (APTR)s;
    io->io_Length = -1;
    DoIO((struct IORequest *)io);
}

/* pixels of the interior that are not the background */
static LONG drawn(struct Window *w)
{
    LONG x, y, n = 0;

    for (y = w->BorderTop; y < w->Height - w->BorderBottom; y++)
        for (x = w->BorderLeft; x < w->Width - w->BorderRight; x++)
            if (ReadPixel(w->RPort, x, y))
                n++;
    return n;
}

static void run(BOOL pending)
{
    struct IOStdReq *io = request(), *rd = request();
    struct Window *w, *other;
    ULONG *memory;
    ULONG size = 2048, i;
    char c;

    Printf((STRPTR)"-- %s\n", (ULONG)(pending ? "read pending" : "idle"));
    w = open_window("first");
    io->io_Data = w;
    io->io_Length = sizeof(*w);
    if (OpenDevice((STRPTR)"console.device", 0, (struct IORequest *)io, 0)) {
        check(FALSE, "console.device opens");
        return;
    }
    con_write(io, "abc");
    *rd = *io;
    rd->io_Message.mn_ReplyPort = CreateMsgPort();
    rd->io_Command = CMD_READ;
    rd->io_Data = &c;
    rd->io_Length = 1;
    if (pending)
        SendIO((struct IORequest *)rd);
    check(drawn(w) > 0, "the console has drawn");

    CloseWindow(w);
    /* whoever gets the window's memory next must find it untouched */
    memory = AllocMem(size, MEMF_PUBLIC);
    for (i = 0; i < size / 4; i++)
        memory[i] = 0x55555555;
    Delay(10);
    for (i = 0; i < size / 4 && memory[i] == 0x55555555; i++)
        ;
    check(i == size / 4, "memory allocated after CloseWindow() untouched");
    FreeMem(memory, size);

    other = open_window("second");
    Delay(10);
    check(drawn(other) == 0, "idle unit draws nothing in the next window");
    con_write(io, "abc\n\f");
    check(io->io_Error == 0, "a write returns");
    if (!pending) {
        SendIO((struct IORequest *)rd);
        Delay(5);
    }
    check(!CheckIO((struct IORequest *)rd), "a read waits");
    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);
    check(rd->io_Error == IOERR_ABORTED, "and can be aborted");
    check(drawn(other) == 0, "commands draw nothing in the next window");
    CloseDevice((struct IORequest *)io);
    Delay(5);
    check(drawn(other) == 0, "nor does CloseDevice()");

    io->io_Data = other;
    io->io_Length = sizeof(*other);
    if (OpenDevice((STRPTR)"console.device", 0, (struct IORequest *)io, 0) == 0) {
        con_write(io, "abc");
        check(drawn(other) > 0, "a new unit works on the next window");
        CloseDevice((struct IORequest *)io);
    } else {
        check(FALSE, "console.device opens again");
    }
    CloseWindow(other);
    drop(rd);
    drop(io);
}

/* a unit gives back all of its memory */
static void memory(void)
{
    struct IOStdReq *io = request();
    struct Window *w = open_window("memory");
    ULONG before = 0;
    int i;

    Printf((STRPTR)"-- memory\n");
    for (i = 0; i < 4; i++) {
        if (i == 1)
            before = AvailMem(0);   /* the first open may load something */
        io->io_Data = w;
        io->io_Length = sizeof(*w);
        if (OpenDevice((STRPTR)"console.device", 0, (struct IORequest *)io, 0)) {
            check(FALSE, "console.device opens");
            return;
        }
        con_write(io, "abc\n");
        CloseDevice((struct IORequest *)io);
    }
    check(AvailMem(0) == before, "three units later the same memory is free");
    CloseWindow(w);

    /* the window closed first, with input the unit has not read */
    for (i = 0; i < 4; i++) {
        if (i == 1)
            before = AvailMem(0);
        w = open_window("memory");
        io->io_Data = w;
        io->io_Length = sizeof(*w);
        if (OpenDevice((STRPTR)"console.device", 0, (struct IORequest *)io, 0)) {
            check(FALSE, "console.device opens");
            return;
        }
        SizeWindow(w, -8, -8);
        Delay(5);
        if (w->Width != 92)
            check(FALSE, "the window was sized");
        CloseWindow(w);
        CloseDevice((struct IORequest *)io);
    }
    check(AvailMem(0) == before, "also when the window was closed first with input pending");
    drop(io);
}

int main(void)
{
    run(FALSE);
    run(TRUE);
    memory();
    Printf((STRPTR)(errors ? "FAIL\n" : "PASS\n"));
    return errors ? 20 : 0;
}
