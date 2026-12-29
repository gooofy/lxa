/*
 * Probe (Task S12e): "*" and "CONSOLE:" in a process without a console
 * (pr_ConsoleTask NULL), for reading and for writing, and which programs
 * Run starts without one.
 *
 * The probe starts copies of itself, which write what they find to a file.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;

static char result[] = "T:probe-nocon";
static char self[256], command[400], text[2000];

static char *add(char *p, const char *s)
{
    while ((*p = *s++))
        p++;
    return p;
}

static char *number(char *p, LONG v)
{
    char d[12];
    int n = 0;
    ULONG u = v < 0 ? -v : v;

    if (v < 0)
        *p++ = '-';
    do {
        d[n++] = '0' + u % 10;
        u /= 10;
    } while (u);
    while (n)
        *p++ = d[--n];
    *p = 0;
    return p;
}

static char *try(char *p, const char *name, LONG mode)
{
    BPTR f;
    char buffer[4];

    p = add(add(p, "  "), name);
    p = add(p, mode == MODE_OLDFILE ? " old: " : mode == MODE_NEWFILE ? " new: " : " readwrite: ");
    SetIoErr(-7);
    f = Open((STRPTR)name, mode);
    p = number(add(p, f ? "opened, IoErr " : "not opened, IoErr "), IoErr());
    if (f) {
        LONG n;

        p = add(p, IsInteractive(f) ? ", interactive" : ", not interactive");
        p = add(p, ((struct FileHandle *)BADDR(f))->fh_Type ? ", a handler" : ", no handler");
        SetIoErr(-7);
        n = Write(f, (APTR)"nocon\n", 6);
        p = number(add(number(add(p, ", Write "), n), "/"), IoErr());
        if (!IsInteractive(f)) {
            SetIoErr(-7);
            n = Read(f, buffer, 1);
            p = number(add(number(add(p, ", Read "), n), "/"), IoErr());
        }
        p = number(add(p, ", Close "), Close(f));
    }
    return add(p, "\n");
}

static struct MsgPort *port_of(BPTR f)
{
    return f ? ((struct FileHandle *)BADDR(f))->fh_Type : NULL;
}

static char *handle(char *p, BPTR f)
{
    return add(p, !f ? "none" : !port_of(f) ? "NIL:" : IsInteractive(f) ? "interactive" : "a file");
}

/* "console:x" is left out: without a console 3.1 crashes with it */
static char *tries(char *p)
{
    p = try(p, "*", MODE_OLDFILE);
    p = try(p, "*", MODE_NEWFILE);
    p = try(p, "*", MODE_READWRITE);
    p = try(p, "CONSOLE:", MODE_OLDFILE);
    p = try(p, "CONSOLE:", MODE_NEWFILE);
    p = try(p, "NIL:", MODE_NEWFILE);
    return p;
}

/* everything there is to find out in this process */
static char *look(char *p)
{
    p = handle(add(p, "  Input() "), Input());
    p = handle(add(p, ", Output() "), Output());
    p = add(p, !GetConsoleTask() ? ", no console\n" : GetConsoleTask() == port_of(Output()) ? ", console: that of Output()\n"
                                                    : ", another console\n");
    return tries(p);
}

static void child(void)
{
    char *end = look(text);
    BPTR f = Open((STRPTR)"T:probe-nocon.new", MODE_NEWFILE);

    if (f) {
        Write(f, text, end - text);
        Close(f);
        Rename((STRPTR)"T:probe-nocon.new", (STRPTR)result);
    }
}

static void show(const char *what)
{
    BPTR f = 0;
    LONG n, wait;

    for (wait = 0; wait < 100 && !(f = Open((STRPTR)result, MODE_OLDFILE)); wait++)
        Delay(5);
    n = f ? Read(f, text, sizeof(text) - 1) : 0;
    text[n < 0 ? 0 : n] = 0;
    probe_s(what);
    probe_ch('\n');
    probe_s(n > 0 ? text : "  no answer\n");
    if (f)
        Close(f);
    DeleteFile((STRPTR)result);
}

/* is there a window of that name?  Waits up to 2 seconds for its end. */
static void window_goes(const char *title)
{
    struct Screen *s;
    struct Window *w;
    LONG wait;
    BOOL found = TRUE;

    for (wait = 0; wait < 20 && found; wait++) {
        ULONG lock = LockIBase(0);

        found = FALSE;
        for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
            for (w = s->FirstWindow; w; w = w->NextWindow) {
                const char *a = (const char *)w->Title, *b = title;

                while (a && *a && *a == *b) {
                    a++;
                    b++;
                }
                if (a && !*a && !*b)
                    found = TRUE;
            }
        UnlockIBase(lock);
        if (found)
            Delay(5);
    }
    probe_s("  the window ");
    probe_s(title);
    probe_s(found ? " stays\n" : " goes\n");
}

int main(int argc, char **argv)
{
    struct MsgPort *old = GetConsoleTask();
    BPTR window, f;

    if (argc > 1) {
        child();
        return 0;
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase || !GetProgramName((STRPTR)self, sizeof(self)))
        return 20;
    SetConsoleTask(NULL);
    tries(text);
    SetConsoleTask(old);
    probe_s("pr_ConsoleTask 0\n");
    probe_s(text);

    window = Open((STRPTR)"CON:0/20/400/60/nocon", MODE_NEWFILE);
    if (!window)
        return 20;
    add(add(add(command, "Run "), self), " x");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("Run, in a shell with a window");
    add(add(add(command, "Run >NIL: "), self), " x");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("Run >NIL:, in a shell with a window");
    add(add(add(command, "Run >T:probe-nocon.log "), self), " x");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("Run >file, in a shell with a window");
    add(add(add(command, "Run "), self), " <NIL: x");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("Run, the program's input NIL:");
    add(add(add(command, "Run "), self), " >NIL: x");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("Run, the program's output NIL:");
    add(add(command, self), " x");
    SystemTags((STRPTR)command, SYS_Input, Open((STRPTR)"CON:400/20/200/60/nocon 2", MODE_NEWFILE), SYS_Output, 0,
               SYS_Asynch, TRUE, TAG_END);
    show("System(), asynchronous, input a window, output 0");
    window_goes("nocon 2");
    SystemTags((STRPTR)command, SYS_Input, Open((STRPTR)"NIL:", MODE_OLDFILE), SYS_Output,
               Open((STRPTR)"CON:400/20/200/60/nocon 3", MODE_NEWFILE), SYS_Asynch, TRUE, TAG_END);
    show("System(), asynchronous, input NIL:, output a window");
    window_goes("nocon 3");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("System(), input a window, output 0");
    add(command, "Run >NIL: Execute T:probe-nocon.script");
    f = Open((STRPTR)"T:probe-nocon.script", MODE_NEWFILE);
    if (f) {
        Write(f, text, add(add(text, self), " x\n") - text);
        Close(f);
    }
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("a command file started with Run >NIL:");
    add(command, "Run Execute T:probe-nocon.script");
    SystemTags((STRPTR)command, SYS_Input, window, SYS_Output, 0, TAG_END);
    show("a command file started with Run");
    Delay(25);
    DeleteFile((STRPTR)"T:probe-nocon.script");
    DeleteFile((STRPTR)"T:probe-nocon.log");
    SystemTags((STRPTR)"Run Wait 6", SYS_Input, window, SYS_Output, 0, TAG_END);
    Close(window);
    probe_s("closed while Wait, started with Run, holds it\n");
    window_goes("nocon");
    Delay(250);
    probe_s("after its end\n");
    window_goes("nocon");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
