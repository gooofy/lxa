/*
 * Probe (Task S23): console windows with options that several processes use: closed by
 * another process than the one that opened them, given to System(), Run and NewShell,
 * and "*" and "CONSOLE:" with options behind them.
 */
#include "consteps.h"
#include <dos/dostags.h>

static void say(const char *what)
{
    struct Window *w = new_window();

    probe_s(what);
    probe_s(w ? ": window\n" : ": no window\n");
}

static void closer(void)
{
    Write(con, (APTR)"y", 1);
    r.result = Close(con);
    Forbid();
    r.done = 1;
}

static void wait_done(void)
{
    int i;

    for (i = 0; i < 100 && !r.done; i++)
        Delay(1);
    Delay(5);
}

/* what is left of the window goes */
static void clear(void)
{
    struct Window *w = new_window();

    if (!w)
        return;
    ActivateWindow(w);
    Delay(3);
    key(KEY_BACKSLASH, IEQUALIFIER_CONTROL);
    Delay(8);
    say("  Ctrl-\\");
    if ((w = new_window())) {
        click_close(w);
        Delay(8);
        say("  close gadget");
    }
}

static void other_process(const char *name)
{
    P_SECTION(name);
    note_windows();
    con = Open((STRPTR)name, MODE_NEWFILE);
    if (!con)
        return;
    say("opened here");
    r.done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)closer, NP_Name, (ULONG)"closer", NP_StackSize, 8192, TAG_END);
    wait_done();
    P_LONG("closed there", r.result);
    say("  then");
    clear();
}

/* in: the window is SYS_Input and SYS_Output is 0; else SYS_Output, and the input NIL: */
static void command(const char *name, const char *line, BOOL in, BOOL asynch)
{
    BPTR nil = in ? 0 : Open((STRPTR)"NIL:", MODE_OLDFILE);
    LONG rc;

    P_SECTION(name);
    note_windows();
    con = Open((STRPTR)name, MODE_NEWFILE);
    if (!con)
        return;
    probe_s(line);
    probe_s(in ? ", its input" : ", its output");
    probe_s(asynch ? ", asynchronous\n" : "\n");
    rc = SystemTags((STRPTR)line, SYS_Input, in ? con : nil, SYS_Output, in ? 0 : con, SYS_Asynch, asynch,
                    SYS_UserShell, TRUE, TAG_END);
    P_LONG("System()", rc);
    Delay(25);
    say("  then");
    if (!asynch) {
        P_LONG("Close()", Close(con));
        if (nil)
            Close(nil);
        Delay(3);
        say("  then");
    }
    clear();
}

static void script(const char *text)
{
    BPTR f = Open((STRPTR)"RAM:conshared.script", MODE_NEWFILE);

    if (f) {
        Write(f, (APTR)text, strlen(text));
        Close(f);
    }
}

static void new_shell(const char *name, const char *text)
{
    static char line[160];

    P_SECTION(name);
    probe_s(text);
    script(text);
    strcpy(line, "NewShell \"");
    strcat(line, name);
    strcat(line, "\" FROM RAM:conshared.script");
    note_windows();
    P_LONG("System()", SystemTags((STRPTR)line, TAG_END));
    Delay(60);
    say("  then");
    clear();
}

static void star(const char *name)
{
    P_SECTION(name);
    note_windows();
    con = Open((STRPTR)name, MODE_NEWFILE);
    if (!con) {
        P_LONG("Open() fails", IoErr());
        return;
    }
    say("opened");
    P_LONG("Write()", Write(con, (APTR)"", 0));
    Delay(2);
    say("  then");
    Close(con);
}

int main(void)
{
    struct MsgPort *old;
    BPTR own;

    if (!open_intuition())
        return 20;
    other_process("CON:10/20/300/100/plain/CLOSE");
    other_process("CON:10/20/300/100/auto/AUTO/CLOSE");
    other_process("CON:10/20/300/100/wait/WAIT/CLOSE");
    other_process("CON:10/20/300/100/both/AUTO/CLOSE/WAIT");

    command("CON:10/20/300/100/out/AUTO", "Echo hello", FALSE, FALSE);
    command("CON:10/20/300/100/out/AUTO", "Echo hello", FALSE, TRUE);
    command("CON:10/20/300/100/out/AUTO/WAIT", "Echo hello", FALSE, TRUE);
    command("CON:10/20/300/100/in/AUTO", "Echo hello", TRUE, FALSE);
    command("CON:10/20/300/100/in/AUTO", "Echo hello", TRUE, TRUE);
    command("CON:10/20/300/100/in/AUTO/WAIT", "Echo hello", TRUE, TRUE);
    command("CON:10/20/300/100/silent/AUTO/WAIT", "Echo >NIL: hello", TRUE, TRUE);
    command("CON:10/20/300/100/star/AUTO", "Echo >* hello", TRUE, FALSE);
    command("CON:10/20/300/100/star/AUTO/WAIT", "Echo >* hello", TRUE, TRUE);
    command("CON:10/20/300/100/run/AUTO", "Run Echo hello", TRUE, TRUE);
    command("CON:10/20/300/100/run/AUTO/WAIT", "Run Echo hello", TRUE, TRUE);
    command("CON:10/20/300/100/run/AUTO", "Run >NIL: Echo hello", TRUE, TRUE);

    new_shell("CON:10/20/400/100/shell/CLOSE", "Echo hello\n");
    new_shell("CON:10/20/400/100/shell/AUTO/CLOSE", "Echo hello\n");
    new_shell("CON:10/20/400/100/shell/CLOSE", "Echo hello\nEndCLI\n");
    new_shell("CON:10/20/400/100/shell/AUTO/CLOSE/WAIT", "Echo hello\nEndCLI\n");

    own = Open((STRPTR)"CON:10/20/300/100/own", MODE_NEWFILE);
    old = SetConsoleTask(((struct FileHandle *)BADDR(own))->fh_Type);
    star("*");
    star("*/AUTO");
    star("*10/20/300/100/x/AUTO");
    star("CONSOLE:");
    star("CONSOLE:10/20/300/100/x/AUTO/WAIT");
    star("console:/AUTO");
    SetConsoleTask(old);
    Close(own);

    DeleteFile((STRPTR)"RAM:conshared.script");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
