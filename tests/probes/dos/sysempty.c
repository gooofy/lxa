/*
 * Probe (Phase 294): System() with a line in which there is nothing to run, when its
 * input is a console window, too: does a shell wait there for commands?  What a
 * carriage return is, and what comes of a line longer than the shell's buffer.
 */
#include <string.h>
#include "conwin.h"

#define ME      "SYS:Tests/Probes/dos/sysempty "
#define OUTFILE "T:sysempty.out"
#define INFILE  "T:sysempty.in"
#define SCRIPT  "T:sysempty.script"
#define CONSOLE "CON:20/30/400/100/sysempty"

static void write_file(const char *name, const char *text)
{
    BPTR f = Open((STRPTR)name, MODE_NEWFILE);

    if (f) {
        Write(f, (APTR)text, strlen(text));
        Close(f);
    }
}

/* control characters are seen, long runs of one character are counted */
static void show_line(const char *s, LONG n)
{
    LONG i, run;

    for (i = 0; i < n; i += run) {
        for (run = 1; i + run < n && s[i + run] == s[i]; run++)
            ;
        if (run > 20) {
            probe_ch('<');
            probe_dec(run);
            probe_s(s[i] == '\n' ? " times \\n>" : " spaces>");
            continue;
        }
        run = 1;
        if (s[i] == '\n')
            probe_s("\\n");
        else if (s[i] == '\r')
            probe_s("\\r");
        else if (s[i] == '\t')
            probe_s("\\t");
        else if (s[i] == '\f')
            probe_s("\\f");
        else
            probe_ch(s[i]);
    }
}

static void show_output(void)
{
    static char buf[4000];
    BPTR f = Open((STRPTR)OUTFILE, MODE_OLDFILE);
    LONG n = f ? Read(f, buf, sizeof(buf)) : 0, i, k;

    if (f)
        Close(f);
    for (i = 0; i < n; i = k + 1) {
        for (k = i; k < n && buf[k] != '\n'; k++)
            ;
        probe_s("    | ");
        show_line(buf + i, k - i);
        probe_s(k < n ? "\n" : "(no newline)\n");
    }
    DeleteFile((STRPTR)OUTFILE);
}

static void show_command(const char *how, const char *line)
{
    probe_s(how);
    probe_s(" \"");
    if (!strncmp(line, ME, sizeof(ME) - 1)) {
        probe_s("ME ");
        line += sizeof(ME) - 1;
    }
    show_line(line, strlen(line));
    probe_s("\"\n");
}

static void sys(const char *line, const char *input)
{
    BPTR in, out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc, err;

    if (input)
        write_file(INFILE, input);
    in = Open((STRPTR)(input ? INFILE : "NIL:"), MODE_OLDFILE);
    show_command(input ? "input from a file:" : "NIL:", line);
    SetIoErr(0);
    rc = SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, TAG_END);
    err = IoErr();
    P_LONG("  result", rc);
    P_LONG("  IoErr", err);
    if (input)
        P_LONG("  place in the input", Seek(in, 0, OFFSET_CURRENT));
    Close(in);
    Close(out);
    show_output();
}

/* -- a console window as the input -- */

static const char *con_line;
static BPTR con_in, con_out;
static BOOL con_asynch;
static LONG con_result;
static volatile LONG con_running;

static void con_system(void)
{
    con_result = SystemTags((STRPTR)con_line, SYS_Input, con_in, SYS_Output, con_out,
                            SYS_Asynch, con_asynch, TAG_END);
    Forbid();
    con_running = 0;
}

static void console(const char *line, BOOL asynch, BOOL own_output)
{
    static const UWORD endcli[] = {0x12, 0x36, 0x22, 0x33, 0x28, 0x17, KEY_RETURN};
    int i;

    show_command(asynch ? "console, asynchronous:" : "console:", line);
    if (!own_output)
        probe_s("  SYS_Output is 0\n");
    note_windows();
    con_line = line;
    con_asynch = asynch;
    con_in = Open((STRPTR)CONSOLE, MODE_NEWFILE);
    con_out = own_output ? Open((STRPTR)OUTFILE, MODE_NEWFILE) : 0;
    P_BOOL("  window", new_window() != NULL);
    con_running = 1;
    CreateNewProcTags(NP_Entry, (ULONG)con_system, NP_Name, (ULONG)"caller", NP_StackSize, 8192, TAG_END);
    Delay(75);
    P_BOOL("  System() has returned", !con_running);
    if (asynch)
        P_BOOL("  window is still there", new_window() != NULL);
    if (con_running || (asynch && new_window())) {
        if (new_window())
            ActivateWindow(new_window());
        Delay(5);
        for (i = 0; i < 7; i++)
            key(endcli[i], 0);
        Delay(50);
        P_BOOL("  System() has returned after EndCLI", !con_running);
        P_BOOL("  window is still there after EndCLI", new_window() != NULL);
    }
    if (!con_running)
        P_LONG("  result", con_result);
    if (!asynch && !con_running) {
        Close(con_in);
        if (con_out)
            Close(con_out);
    }
    Delay(5);
    if (own_output)
        show_output();
}

/* `n` times c, then text */
static const char *long_line(char c, LONG n, const char *text)
{
    static char line[3000];

    memset(line, c, n);
    strcpy(line + n, text);
    return line;
}

int main(int argc, char **argv)
{
    static const WORD lengths[] = {255, 511, 1022, 1023, 1024, 2000};
    unsigned i;

    if (argc > 1) {                 /* one of the commands */
        Flush(Output());
        show_line((char *)GetArgStr(), strlen((char *)GetArgStr()));
        probe_ch('\n');
        return 0;
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;

    P_SECTION("a console as the input");
    console("", FALSE, TRUE);
    console("", TRUE, TRUE);
    console("", FALSE, FALSE);
    console("", TRUE, FALSE);
    console("\n", FALSE, TRUE);
    console("\n", TRUE, TRUE);
    console(" ", FALSE, TRUE);
    console("Echo one", FALSE, TRUE);
    console("Echo one", TRUE, TRUE);

    P_SECTION("carriage return and other characters");
    sys("\r", "Echo from the file\n");
    sys("\r\n", "Echo from the file\n");
    sys(" \t\n \n", "Echo from the file\n");
    sys("\f", NULL);
    sys("\r\nEcho two", NULL);
    sys(" \r\nEcho two", NULL);
    sys("Echo one\r\nEcho two\r\n", NULL);
    sys("Echo one\r", NULL);
    sys("Echo\r", NULL);
    sys("Echo \r", NULL);
    sys("Echo\rone", NULL);
    sys("\rEcho one", NULL);
    sys(ME "args one\r\nEcho two", NULL);
    sys(ME "args one \r \r\nEcho two", NULL);
    sys(ME "args one\t \nEcho two", NULL);
    sys("Echo >" SCRIPT " one\r\nType " SCRIPT, NULL);
    sys("Echo [`Echo one\r`]", NULL);
    write_file(SCRIPT, "Echo one\r\n\r\nEcho two\r\n");
    sys("Execute " SCRIPT, NULL);
    write_file(SCRIPT, "Echo one\n\r\nEcho two\n");
    sys("Execute " SCRIPT, NULL);
    DeleteFile((STRPTR)SCRIPT);

    P_SECTION("long lines");
    for (i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
        sys(long_line(' ', lengths[i], ""), "Echo from the file\n");
    for (i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
        sys(long_line(' ', lengths[i], "Echo one\nEcho two"), "Echo from the file\n");
    for (i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
        sys(long_line('\n', lengths[i], "Echo one\nEcho two"), "Echo from the file\n");

    DeleteFile((STRPTR)INFILE);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
