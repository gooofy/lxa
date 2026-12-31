/*
 * Probe (Phase 294): a command in backticks that fails, in System() and in a command
 * file: does its line run, do the lines after it, and which code comes back?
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

#define ME      "SYS:Tests/Probes/dos/backticks "
#define OUTFILE "T:backticks.out"
#define SCRIPT  "T:backticks.script"

static void show_output(void)
{
    static char buf[2000];
    BPTR f = Open((STRPTR)OUTFILE, MODE_OLDFILE);
    LONG n = f ? Read(f, buf, sizeof(buf)) : 0, i;

    for (i = 0; i < n; i++) {
        if (!i || buf[i - 1] == '\n')
            probe_s("    | ");
        probe_ch(buf[i]);
    }
    if (n > 0 && buf[n - 1] != '\n')
        probe_s("(no newline)\n");
    if (f)
        Close(f);
    DeleteFile((STRPTR)OUTFILE);
}

static void show_lines(const char *how, const char *s)
{
    probe_s(how);
    probe_s(" \"");
    for (; *s; s++)
        if (*s == '\n')
            probe_s("\\n");
        else if (!strncmp(s, ME, sizeof(ME) - 1)) {
            probe_s("ME ");
            s += sizeof(ME) - 2;
        } else
            probe_ch(*s);
    probe_s("\"\n");
}

static void run(const char *how, const char *shown, const char *line)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc, err;

    show_lines(how, shown);
    SetIoErr(0);
    rc = SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, TAG_END);
    err = IoErr();
    P_LONG("  result", rc);
    P_LONG("  IoErr", err);
    Close(in);
    Close(out);
    show_output();
}

static void write_file(const char *name, const char *text)
{
    BPTR f = Open((STRPTR)name, MODE_NEWFILE);

    if (f) {
        Write(f, (APTR)text, strlen(text));
        Close(f);
    }
}

/* the lines by System(), then the same from a file */
static void both(const char *lines)
{
    run("System:", lines, lines);
    write_file(SCRIPT, lines);
    run("file:", lines, "Execute " SCRIPT);
    DeleteFile((STRPTR)SCRIPT);
}

/* one of the commands: what it writes, then its return code */
static int command(char **argv)
{
    LONG rc = 0;

    if (!strcmp(argv[1], "number")) {               /* of this shell's process */
        Printf((STRPTR)"%ld\n", ((struct Process *)FindTask(NULL))->pr_TaskNum);
        return 0;
    }
    if (!strcmp(argv[1], "same")) {
        StrToLong((STRPTR)argv[2], &rc);
        PutStr((STRPTR)(rc == ((struct Process *)FindTask(NULL))->pr_TaskNum ? "the same process\n" : "another process\n"));
        return 0;
    }
    PutStr((STRPTR)argv[1]);
    PutStr((STRPTR)"\n");
    StrToLong((STRPTR)argv[2], &rc);
    SetIoErr(rc >= 10 ? 205 : 0);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc > 2)
        return command(argv);
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;

    both("Echo `" ME "said 5`\nEcho two");
    both("Echo `" ME "said 10`\nEcho two");
    both("Echo `" ME "said 20`\nEcho two");
    both("Echo `" ME "said 10`");
    both("Echo `Type nofile`\nNoSuch2");
    both("Echo `" ME "said 5`\nEcho $RC $Result2\nEcho three");
    both("Echo `" ME "one 10` `" ME "two 0`\nEcho two");
    both("Echo `" ME "one 0` `" ME "two 10`\nEcho two");
    both(ME "`" ME "outer 10` 0\nEcho two");
    both(ME "outer `" ME "10 0`\nEcho two");
    both("Set backticks `" ME "said 10`\nEcho \"[$backticks]\"");
    both("FailAt 21\nEcho `" ME "said 10`\nEcho $RC\nEcho two");
    both("FailAt 5\nEcho `" ME "said 5`\nEcho two");
    both("Echo `Quit 5`\nEcho two");
    both("FailAt 5\nEcho `Quit 5`\nEcho two");
    both("If EXISTS T:\nEcho `" ME "said 10`\nEndIf\nEcho two");
    both("Echo `FailAt 30`\n" ME "then 20\nEcho two");
    both("Echo `Skip there`\nEcho two\nLab there\nEcho three");
    both("FailAt 21\nEcho [`Echo >NoSuch:x one`]\nEcho two");
    both("FailAt 21\nEcho [`NoSuch`] [`" ME "two 0`]\nEcho two");
    both("Echo >T:backticks.other `" ME "said 10`\nEcho two");
    P_BOOL("the file is there", !!DeleteFile((STRPTR)"T:backticks.other"));
    both("Echo [`Echo >T:backticks.other one`]\nType T:backticks.other");
    both("Echo >T:backticks.other old\nEcho `Echo \"a >T:backticks.other b\"`\nType T:backticks.other");
    both("Echo one\nEcho >T:backticks.other [`Echo two`]\nType T:backticks.other");
    both(ME "same `" ME "number 0`");
    both("Wait 0\nEcho [`Status COMMAND Wait`]\nEcho \"[`Status COMMAND Echo`]\" FIRST 4");
    both("Echo `Set backticks inside`\nEcho $backticks");
    both("Set backticks outside\nEcho `Echo $backticks`");
    both("Alias say Echo said\nEcho `say this`\nsay that");
    both("Alias bad Echo `" ME "said 10`\nbad one\nEcho two");
    write_file(SCRIPT ".2", "Echo one\n" ME "said 10\nEcho two\n");
    both("Echo `Execute " SCRIPT ".2`\nEcho three");
    write_file(SCRIPT ".2", "Echo one\nEcho two\n");
    both("Echo `Execute " SCRIPT ".2`\nEcho three");
    DeleteFile((STRPTR)SCRIPT ".2");
    DeleteFile((STRPTR)"T:backticks.other");
    return 0;
}
