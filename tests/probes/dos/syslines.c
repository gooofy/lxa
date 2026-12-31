/*
 * Probe (Phase 294): System() and Execute() with more than one line: which of them
 * run, after an error, too, what the lines share, what a command reads from its
 * input meanwhile, and what is returned.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define ME      "SYS:Tests/Probes/dos/syslines "
#define OUTFILE "T:syslines.out"
#define INFILE  "T:syslines.in"
#define SCRIPT  "T:syslines.script"

static void write_file(const char *name, const char *text)
{
    BPTR f = Open((STRPTR)name, MODE_NEWFILE);

    if (f) {
        Write(f, (APTR)text, strlen(text));
        Close(f);
    }
}

static void show_text(const char *s, LONG n)
{
    BOOL begins = TRUE;

    while (n-- > 0) {
        if (begins)
            probe_s("    | ");
        begins = *s == '\n';
        probe_ch(*s++);
    }
    if (!begins)
        probe_s("(no newline)\n");
}

static void show_output(void)
{
    static char buf[2000];
    BPTR f = Open((STRPTR)OUTFILE, MODE_OLDFILE);
    LONG n = f ? Read(f, buf, sizeof(buf)) : 0;

    show_text(buf, n);
    if (f)
        Close(f);
    DeleteFile((STRPTR)OUTFILE);
}

static void show_command(const char *how, const char *line)
{
    probe_s(how);
    probe_s(" \"");
    for (; *line; line++)
        if (*line == '\n')
            probe_s("\\n");
        else if (!strncmp(line, ME, sizeof(ME) - 1)) {
            probe_s("ME ");
            line += sizeof(ME) - 2;
        } else
            probe_ch(*line);
    probe_s("\"\n");
}

/* input: NULL is NIL: for System() and 0 for Execute() */
static void sys(const char *line, const char *input)
{
    BPTR in, out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc, err;

    if (input)
        write_file(INFILE, input);
    in = Open((STRPTR)(input ? INFILE : "NIL:"), MODE_OLDFILE);
    show_command(input ? "System, input from a file:" : "System:", line);
    SetIoErr(0);
    rc = SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, TAG_END);
    err = IoErr();
    P_LONG("  result", rc);
    P_LONG("  IoErr", err);
    if (input) {
        P_LONG("  place in the input", Seek(in, 0, OFFSET_CURRENT));
        DeleteFile((STRPTR)INFILE);
    }
    Close(in);
    Close(out);
    show_output();
}

static void execute(const char *line, const char *input)
{
    BPTR in = 0, out = Open((STRPTR)OUTFILE, MODE_NEWFILE);

    if (input) {
        write_file(INFILE, input);
        in = Open((STRPTR)INFILE, MODE_OLDFILE);
    }
    show_command(input ? "Execute, input from a file:" : "Execute, no input:", line);
    P_LONG("  result", Execute((STRPTR)line, in, out));
    if (in)
        Close(in);
    Close(out);
    show_output();
    DeleteFile((STRPTR)INFILE);
}

static void asynch(const char *line)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)OUTFILE, MODE_NEWFILE);

    show_command("asynchronous System:", line);
    P_LONG("  result", SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, SYS_Asynch, TRUE, TAG_END));
    Delay(50);
    show_output();
}

static void yes(const char *label, LONG v)
{
    probe_s(label);
    probe_s(v ? ": yes\n" : ": no\n");
}

/* one of the lines */
static int command(int argc, char **argv)
{
    struct CommandLineInterface *cli = Cli();
    char buf[100];
    LONG n;

    Flush(Output());                            /* what the shell has written before */
    if (!strcmp(argv[1], "rc")) {
        SetIoErr(argv[2][0] == '1' ? 205 : 0);
        return argv[2][0] == '1' ? 10 : argv[2][0] == '2' ? 20 : 5;
    }
    if (!strcmp(argv[1], "args")) {
        show_text((char *)GetArgStr(), strlen((char *)GetArgStr()));
        for (n = 2; n < argc; n++)
            P_STR("argument", argv[n]);
    }
    if (!strcmp(argv[1], "read")) {             /* unbuffered */
        n = Read(Input(), buf, sizeof(buf));
        P_LONG("read", n);
        show_text(buf, n);
    }
    if (!strcmp(argv[1], "execute"))            /* its own arguments are in its input, too */
        P_LONG("result", Execute((STRPTR)"Echo two", Input(), Output()));
    if (!strcmp(argv[1], "cli")) {
        yes("Input() is cli_StandardInput", Input() == cli->cli_StandardInput);
        yes("Input() is cli_CurrentInput", Input() == cli->cli_CurrentInput);
        yes("cli_CurrentInput is cli_StandardInput", cli->cli_CurrentInput == cli->cli_StandardInput);
        yes("cli_Interactive", cli->cli_Interactive);
        yes("cli_Background", cli->cli_Background);
        P_LONG("cli_FailLevel", cli->cli_FailLevel);
        P_LONG("cli_ReturnCode", cli->cli_ReturnCode);
    }
    return 0;
}

int main(int argc, char **argv)
{
    static char lines[1500];
    int i;

    if (argc > 1)
        return command(argc, argv);
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;    /* no requester for NoSuch: */

    /* which lines run */
    sys("Echo one\nEcho two", NULL);
    sys("Echo one\nEcho two\n", NULL);
    sys("Echo one\n", NULL);
    sys("\n\nEcho one\n\n  \nEcho two\n\n", NULL);
    sys("\n", NULL);
    sys("", NULL);
    sys("; a comment\nEcho one ; more\nEcho two", NULL);
    sys("Echo \"one\nEcho two\"\nEcho three", NULL);
    sys("Echo one +\nEcho two", NULL);
    sys("Echo one +\ntwo three\nEcho four", NULL);
    sys("Echo one+\ntwo", NULL);
    sys("Echo one + two", NULL);
    sys("Echo one +", NULL);
    sys("+\nEcho two", NULL);
    sys(ME "args one +\ntwo three\nEcho four", NULL);
    sys(ME "args \"one +\ntwo\"\nEcho four", NULL);
    sys(ME "args one ; more +\nEcho four", NULL);
    sys(ME "args one + \nEcho four", NULL);
    sys(ME "args one +\ntwo +\nthree\nEcho four", NULL);
    sys(ME "args one +\n>NIL: two\nEcho four", NULL);
    sys("Echo+\nEcho four", NULL);
    write_file(SCRIPT, "Echo one +\ntwo three\nEcho four\n" ME "args one +\ntwo\nEcho five\n");
    sys("Execute " SCRIPT, NULL);

    /* errors, and the result */
    sys("NoSuchCommand\nEcho two", NULL);
    sys("NoSuchCommand\n", NULL);
    sys("Echo one\nNoSuchCommand", NULL);
    sys(ME "rc 5\nEcho $RC $Result2", NULL);
    sys(ME "rc 10\nEcho $RC $Result2", NULL);
    sys(ME "rc 20\nEcho $RC $Result2", NULL);
    sys("Echo one\n" ME "rc 5", NULL);
    sys("Echo one\n" ME "rc 5\n", NULL);
    sys("Echo one\n" ME "rc 5\n\n", NULL);
    sys("Echo one\n" ME "rc 10", NULL);
    sys("FailAt 21\n" ME "rc 20\nEcho two", NULL);
    sys("FailAt 5\n" ME "rc 5\nEcho two", NULL);
    sys("Echo >NoSuch:x one\nEcho two", NULL);
    sys("Type NoSuch:x\nEcho two", NULL);

    /* what belongs to more than one line */
    sys("Set lines hello\nEcho $lines", NULL);
    sys("Alias say Echo said\nsay hello", NULL);
    sys("CD RAM:\nCD", NULL);
    sys("If EXISTS T:nosuchfile\nEcho yes\nElse\nEcho no\nEndIf\nEcho end", NULL);
    sys("Skip there\nEcho one\nLab there\nEcho two", NULL);
    sys("Skip nowhere\nEcho one", NULL);
    write_file(SCRIPT, "Skip nowhere\nEcho one\n");
    sys("Execute " SCRIPT, NULL);
    DeleteFile((STRPTR)SCRIPT);
    sys("Lab again\nEcho one\nIf EXISTS " SCRIPT "\nQuit 5\nEndIf\nEcho >" SCRIPT " x\nSkip again BACK\nEcho two", NULL);
    DeleteFile((STRPTR)SCRIPT);
    sys("Quit 5\nEcho two", NULL);
    sys("Echo one\nEndCLI\nEcho two", NULL);

    /* command files in between */
    write_file(SCRIPT, "Echo in the file\n");
    sys("Execute " SCRIPT "\nEcho after", NULL);
    write_file(SCRIPT, "Echo in the file\n" ME "rc 10\nEcho still in the file\n");
    sys("Execute " SCRIPT "\nEcho after", NULL);
    write_file(SCRIPT, "Quit 5\n");
    sys("Execute " SCRIPT "\nEcho after", NULL);
    DeleteFile((STRPTR)SCRIPT);

    /* the input of the commands */
    sys(ME "cli", NULL);
    sys("Echo one\n" ME "cli\nEcho two", NULL);
    sys(ME "read\nEcho two", "Echo from the file\nEcho the end\n");
    sys("Echo one\nEcho two\n", "Echo from the file\n");
    sys("", "Echo from the file\n");
    sys("\n", "Echo from the file\n");

    /* a long one */
    lines[0] = 0;
    for (i = 0; i < 40; i++)
        strcat(lines, i % 10 ? "Echo >NIL: a line of some length\n" : "Echo NOLINE .\n");
    strcat(lines, "Echo end");
    sys(lines, NULL);

    execute("Echo one\nEcho two", NULL);
    execute("Echo one\nEcho two\n", NULL);
    execute("NoSuchCommand\nEcho two", NULL);
    execute(ME "rc 10\nEcho $RC", NULL);
    execute(ME "cli\nEcho two", NULL);
    execute(ME "cli\nEcho two", "Echo from the file\n");
    execute(ME "read\nEcho two", "Echo from the file\nEcho the end\n");
    execute("Quit\nEcho two", "Echo from the file\n");
    execute("Echo one\nEcho two", "Echo from the file\n");
    sys(ME "execute\nEcho three", "Echo from the file\n");
    execute("Echo one\nEcho two\n", "Echo from the file\nEcho the end");
    execute(ME "rc 10\nEcho two", "Echo from the file\n");
    execute("", "Echo from the file\n" ME "rc 10\nEcho the end\n");

    asynch("Echo one\nEcho two");
    asynch(ME "rc 10\nEcho two");
    asynch(ME "cli\nEcho two");
    return 0;
}
