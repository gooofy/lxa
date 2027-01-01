/*
 * Probe (Task F1): the command name of a shell, seen by another program: before its
 * first command, after an internal one and after one from C:.  CreateNewProc() gives
 * a process the name of its creator (probe dos/cliname); is a new shell called so?
 */
#include "conopen.h"

#define WINDOW "CON:0/90/400/60/shellname"
#define NOTHING "T:shellname.from"
#define MOST 40

static struct Process *g_before[MOST];

static void note_shells(void)
{
    LONG i;

    for (i = 1; i < MOST; i++)
        g_before[i] = (struct Process *)FindCliProc(i);
}

/* the CLI that was not there when note_shells() looked */
static void look(const char *what)
{
    char name[256];
    LONG i, n;

    name[0] = 0;
    Forbid();
    for (i = 1; i < MOST; i++)
    {
        struct Process *pr = (struct Process *)FindCliProc(i);

        if (pr && pr != g_before[i] && pr->pr_CLI)
        {
            UBYTE *b = (UBYTE *)BADDR(((struct CommandLineInterface *)BADDR(pr->pr_CLI))->cli_CommandName);

            for (n = 0; b && n < b[0]; n++)
                name[n] = b[1 + n];
            name[n] = 0;
            break;
        }
    }
    Permit();
    if (i < MOST)
        P_STR(what, name);
    else
    {
        probe_s(what);
        probe_s(": no shell\n");
    }
}

static void keys(const char *codes, LONG n)
{
    while (n--)
        key(*codes++, 0);
    Delay(25);
}

static void gone(void)
{
    LONG i;

    for (i = 0; i < 100 && new_window(); i++)
        Delay(5);
    P_BOOL("its window is gone", new_window() == NULL);
}

/* an internal command that waits */
static void asks(const char *line)
{
    static const char ret[] = {0x44};
    BPTR fh;

    P_SECTION(line);
    note_windows();
    note_shells();
    fh = Open((STRPTR)WINDOW, MODE_NEWFILE);
    SystemTags((STRPTR)line, SYS_Asynch, TRUE, SYS_Input, fh, SYS_Output, 0, TAG_DONE);
    Delay(25);
    look("while it waits");
    keys(ret, sizeof(ret));
    gone();
}

int main(void)
{
    static const char cd[] = {0x33, 0x22, 0x44}, wait0[] = {0x11, 0x20, 0x17, 0x14, 0x40, 0x0a, 0x44};
    char own[256];
    BPTR fh;

    if (!open_intuition())
        return 20;
    fh = Open((STRPTR)NOTHING, MODE_NEWFILE);
    Write(fh, (APTR)"; nothing\n", 10);
    Close(fh);
    GetProgramName((STRPTR)own, sizeof(own));
    SetProgramName((STRPTR)"creator");

    P_SECTION("NewShell");
    note_windows();
    note_shells();
    SystemTags((STRPTR)"NewShell \"" WINDOW "\" FROM " NOTHING, TAG_DONE);
    Delay(50);
    look("before its first command");
    keys(cd, sizeof(cd));
    look("after CD");
    keys(wait0, sizeof(wait0));
    look("after Wait");
    keys(cd, sizeof(cd));
    look("after CD");
    key(KEY_BACKSLASH, IEQUALIFIER_CONTROL);
    gone();

    asks("Ask what");
    asks("aSk what");

    P_SECTION("Run");
    note_shells();
    SystemTags((STRPTR)"Run >NIL: Wait 2", TAG_DONE);
    Delay(25);
    look("while Wait waits");
    Delay(125);

    SetProgramName((STRPTR)own);
    DeleteFile((STRPTR)NOTHING);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
