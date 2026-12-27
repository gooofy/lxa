/*
 * Probe (Phase 282): what a program finds that NewCLI's FROM file starts.
 * Its Input() is the new console window, not the command file, so it can
 * read keys: Vim starts itself this way.  The same holds in a command file
 * that C:Execute runs, in that shell and in one that System() starts without
 * a console: there Input() is what the shell itself got as input.
 *
 * The probe starts a copy of itself (argument CHILD) from the FROM file.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static char result[] = "T:probe-clifrom";
static char from[] = "T:probe-clifrom.from";
static char inner[] = "T:probe-clifrom.exec";

static LONG len(const char *s)
{
    LONG n = 0;
    while (s[n])
        n++;
    return n;
}

static void put(BPTR f, const char *s)
{
    Write(f, (APTR)s, len(s));
}

static void yes(BPTR f, const char *label, LONG v)
{
    put(f, label);
    put(f, v ? " = yes\n" : " = no\n");
}

/* a key pressed and released, as input.device sends it */
static void press(UWORD code)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq *io = port ? (struct IOStdReq *)CreateExtIO(port, sizeof(*io)) : NULL;
    static struct InputEvent ev;
    int up;

    if (io && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) {
        for (up = 0; up < 2; up++) {
            ev.ie_NextEvent = NULL;
            ev.ie_Class = IECLASS_RAWKEY;
            ev.ie_SubClass = 0;
            ev.ie_Code = code | (up ? IECODE_UP_PREFIX : 0);
            ev.ie_Qualifier = 0;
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

/* wait for a key on a console handle in raw mode, then read it */
static void key(BPTR f, const char *label, BPTR fh)
{
    struct MsgPort *port = ((struct FileHandle *)BADDR(fh))->fh_Type;
    char buf[8];
    LONG n = 0;

    put(f, label);
    if (!IsInteractive(fh) || !port) {
        put(f, " = no console\n");
        return;
    }
    DoPkt(port, ACTION_SCREEN_MODE, DOSTRUE, 0, 0, 0, 0);
    put(f, WaitForChar(fh, 1000) ? " = early," : " = none,");
    press(0x20);                /* the key A */
    if (WaitForChar(fh, 1000000)) {
        put(f, " key,");
        n = Read(fh, buf, sizeof(buf));
    }
    put(f, n == 1 && buf[0] == 'a' ? " a\n" : " nothing\n");
    DoPkt(port, ACTION_SCREEN_MODE, DOSFALSE, 0, 0, 0, 0);
}

/* the same with whole lines, as the window is without raw mode */
static void line(BPTR f, BPTR fh)
{
    char buf[8];
    LONG n = 0;

    put(f, "  a line read from Input()");
    if (!IsInteractive(fh)) {
        put(f, " = no console\n");
        return;
    }
    press(0x20);
    put(f, WaitForChar(fh, 300000) ? " = early," : " = none,");
    press(0x44);                /* Return */
    if (WaitForChar(fh, 1000000)) {
        put(f, " line,");
        n = Read(fh, buf, sizeof(buf));
    }
    put(f, n == 2 && buf[0] == 'a' && buf[1] == '\n' ? " a\n" : " nothing\n");
}

static void child(const char *title, int keys)
{
    struct CommandLineInterface *cli = Cli();
    BPTR f = Open((STRPTR)result, MODE_READWRITE);

    if (!f)
        return;
    Seek(f, 0, OFFSET_END);
    put(f, title);
    put(f, "\n");
    yes(f, "  Input() is a console", IsInteractive(Input()));
    yes(f, "  Output() is a console", IsInteractive(Output()));
    yes(f, "  Input() is cli_StandardInput", Input() == cli->cli_StandardInput);
    yes(f, "  Input() is cli_CurrentInput", Input() == cli->cli_CurrentInput);
    yes(f, "  cli_StandardInput is a console", cli->cli_StandardInput && IsInteractive(cli->cli_StandardInput));
    yes(f, "  cli_CurrentInput is a console", cli->cli_CurrentInput && IsInteractive(cli->cli_CurrentInput));
    yes(f, "  cli_Interactive", cli->cli_Interactive);
    yes(f, "  cli_Background", cli->cli_Background);
    if (keys) {
        key(f, "  a key read from Input()", Input());
        key(f, "  a key read from Output()", Output());
        line(f, Input());
    }
    Close(f);
}

/* what a program reads from Input() in a command file: the shell's input or
 * the next line of the file? */
static void reads(void)
{
    BPTR f = Open((STRPTR)result, MODE_READWRITE);
    struct CommandLineInterface *cli = Cli();
    char buf[80];
    LONG n;

    if (!f)
        return;
    Seek(f, 0, OFFSET_END);
    yes(f, "  Input() is cli_StandardInput", Input() == cli->cli_StandardInput);
    yes(f, "  Input() is cli_CurrentInput", Input() == cli->cli_CurrentInput);
    yes(f, "  cli_Interactive", cli->cli_Interactive);
    put(f, "  read: ");
    n = Read(Input(), buf, sizeof(buf));    /* unbuffered: FGets() finds the arguments */
    if (n > 0)
        Write(f, buf, n);
    else
        put(f, "nothing\n");
    Close(f);
}

/* System("Execute <file>") with the given input */
static void without_console(const char *self, const char *title, const char *input)
{
    BPTR f = Open((STRPTR)inner, MODE_NEWFILE), in, out;

    if (!f)
        return;
    put(f, "\""); put(f, self); put(f, "\" READS\n");
    put(f, "Echo >>"); put(f, result); put(f, " \"  the next line of the file ran\"\n");
    Close(f);
    f = Open((STRPTR)result, MODE_READWRITE);
    if (!f)
        return;
    Seek(f, 0, OFFSET_END);
    put(f, title);
    Close(f);
    in = Open((STRPTR)input, MODE_OLDFILE);
    out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    SystemTags((STRPTR)"Execute T:probe-clifrom.exec", SYS_Input, in, SYS_Output, out, TAG_END);
    Close(in);
    Close(out);
}

int main(int argc, char **argv)
{
    char self[128], buf[256];
    BPTR f;
    LONG n, i;

    if (argc > 1) {
        if (argv[1][0] == 'R')
            reads();
        else if (argv[1][0] == 'F')
            child("started by the FROM file", 1);
        else if (argv[1][0] == 'E')
            child("started by a file that Execute runs", 0);
        else
            child("started by the FROM file after that", 0);
        return 0;
    }
    if (!GetProgramName((STRPTR)self, sizeof(self)))
        return 20;
    DeleteFile((STRPTR)result);
    f = Open((STRPTR)inner, MODE_NEWFILE);
    if (!f)
        return 20;
    put(f, "\""); put(f, self); put(f, "\" EXECUTED\n");
    Close(f);
    f = Open((STRPTR)from, MODE_NEWFILE);
    if (!f)
        return 20;
    put(f, "\""); put(f, self); put(f, "\" FROM\n");
    put(f, "Execute "); put(f, inner); put(f, "\n");
    put(f, "\""); put(f, self); put(f, "\" AGAIN\n");
    put(f, "Echo >>"); put(f, result); put(f, " \"the FROM file ran to its end\"\n");
    put(f, "EndCLI\n");
    Close(f);

    SystemTagList((STRPTR)"NewCLI <NIL: >NIL: CON:0/20/400/100/clifrom FROM T:probe-clifrom.from", NULL);
    Delay(300);
    f = Open((STRPTR)from, MODE_NEWFILE);
    if (f) {
        put(f, "a line of the input\n");
        Close(f);
    }
    without_console(self, "Execute in System(), input NIL:\n", "NIL:");
    without_console(self, "Execute in System(), input a file\n", from);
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
    DeleteFile((STRPTR)inner);
    return 0;
}
