/*
 * Probe (Phase 282): a console window outlives the process that opened it.
 * NewCLI opens the window and ends; the program that its FROM file starts
 * then reads before a key is there, and has to be woken when it comes.
 * While it waits in Read(), another process can write into the window.
 *
 * The probe starts copies of itself (arguments READ and WRITE).
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static char result[] = "T:probe-conowner";
static char from[] = "T:probe-conowner.from";

static void put(BPTR f, const char *s)
{
    LONG n = 0;
    while (s[n])
        n++;
    Write(f, (APTR)s, n);
}

static void add(const char *s)
{
    BPTR f = Open((STRPTR)result, MODE_READWRITE);

    if (f) {
        Seek(f, 0, OFFSET_END);
        put(f, s);
        Close(f);
    }
}

/* the key A pressed and released, as input.device sends it */
static void press(void)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq *io = port ? (struct IOStdReq *)CreateExtIO(port, sizeof(*io)) : NULL;
    static struct InputEvent ev;
    int up;

    if (io && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) {
        for (up = 0; up < 2; up++) {
            ev.ie_Class = IECLASS_RAWKEY;
            ev.ie_Code = 0x20 | (up ? IECODE_UP_PREFIX : 0);
            io->io_Command = IND_WRITEEVENT;
            io->io_Data = &ev;
            io->io_Length = sizeof(ev);
            DoIO((struct IORequest *)io);
        }
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteExtIO((struct IORequest *)io);
    if (port)
        DeletePort(port);
}

int main(int argc, char **argv)
{
    char self[128], buf[256];
    struct MsgPort *port;
    BPTR f;
    LONG n, i;

    if (argc > 1 && argv[1][0] == 'W') {
        Delay(50);              /* the other one waits in Read() */
        add(Write(Output(), "x", 1) == 1 ? "written meanwhile\n" : "not written\n");
        return 0;
    }
    if (argc > 1) {
        port = ((struct FileHandle *)BADDR(Input()))->fh_Type;
        DoPkt(port, ACTION_SCREEN_MODE, DOSTRUE, 0, 0, 0, 0);
        add("reads\n");
        n = Read(Input(), buf, 1);
        add(n == 1 && buf[0] == 'a' ? "read: a\n" : "read: nothing\n");
        DoPkt(port, ACTION_SCREEN_MODE, DOSFALSE, 0, 0, 0, 0);
        return 0;
    }
    if (!GetProgramName((STRPTR)self, sizeof(self)))
        return 20;
    DeleteFile((STRPTR)result);
    f = Open((STRPTR)from, MODE_NEWFILE);
    if (!f)
        return 20;
    put(f, "Run \""); put(f, self); put(f, "\" WRITE\n");
    put(f, "\""); put(f, self); put(f, "\" READ\n");
    put(f, "Echo >>"); put(f, result); put(f, " \"the FROM file ran to its end\"\n");
    put(f, "EndCLI\n");
    Close(f);

    SystemTagList((STRPTR)"NewCLI <NIL: >NIL: CON:0/20/400/100/conowner FROM T:probe-conowner.from", NULL);
    Delay(200);
    add("key pressed\n");
    press();
    Delay(100);
    f = Open((STRPTR)result, MODE_OLDFILE);
    if (f) {
        while ((n = Read(f, buf, sizeof(buf))) > 0)
            for (i = 0; i < n; i++)
                probe_ch(buf[i]);
        Close(f);
    } else
        probe_s("nothing ran\n");
    DeleteFile((STRPTR)result);
    DeleteFile((STRPTR)from);
    return 0;
}
