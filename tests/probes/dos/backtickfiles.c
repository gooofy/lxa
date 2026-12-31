/*
 * Probe (Phase 294): a redirection as the last word in backticks.  Which file is made,
 * under which name, and what is in it?  See dos/backticks.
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

#define ME      "SYS:Tests/Probes/dos/backtickfiles "
#define DRAWER  "T:backticks.d"
#include "backticks.h"

/* the files that a line made or changed in DRAWER, in the order of their names; gone afterwards */
static void show_files(void)
{
    static struct FileInfoBlock __attribute__((aligned(4))) fib;
    static char buf[200];
    char name[108], path[140];

    for (;;) {
        BPTR lock = Lock((STRPTR)DRAWER, SHARED_LOCK), f;
        LONG n;

        name[0] = '\0';
        if (lock && Examine(lock, &fib))
            while (ExNext(lock, &fib))
                if (!name[0] || strcmp((char *)fib.fib_FileName, name) < 0)
                    strcpy(name, (char *)fib.fib_FileName);
        UnLock(lock);
        if (!name[0])
            return;
        strcpy(path, DRAWER "/");
        strcat(path, name);
        f = Open((STRPTR)path, MODE_OLDFILE);
        n = f ? Read(f, buf, sizeof(buf) - 1) : 0;
        if (f)
            Close(f);
        buf[n > 0 ? n : 0] = '\0';
        probe_s("  file ");
        show_lines(name, buf);
        if (!DeleteFile((STRPTR)path))
            return;
    }
}

/* a redirection in the backticks, by System() and from a file; there are files to read and to append to */
static void redirected(const char *lines)
{
    LONG i;

    for (i = 0; i < 2; i++) {
        UnLock(CreateDir((STRPTR)DRAWER));
        write_file(DRAWER "/in", "input\n");
        write_file(DRAWER "/in`", "other input\n");
        write_file(DRAWER "/old", "before\n");
        write_file(SCRIPT, lines);
        run(i ? "file:" : "System:", lines, i ? "Execute " SCRIPT : lines);
        show_files();
    }
    DeleteFile((STRPTR)SCRIPT);
    DeleteFile((STRPTR)DRAWER);
}

/* one of the commands: what it writes, then its return code */
static int command(char **argv)
{
    static char line[80];
    LONG rc = 0;

    if (!strcmp(argv[1], "read")) {
        FGets(Input(), (STRPTR)line, sizeof(line));     /* the arguments */
        PutStr(FGets(Input(), (STRPTR)line, sizeof(line)) ? (STRPTR)line : (STRPTR)"nothing\n");
    } else
        Printf((STRPTR)"%s\n", (LONG)argv[1]);
    StrToLong((STRPTR)argv[2], &rc);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc > 2)
        return command(argv);
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;

    redirected("Echo [`Echo one >" DRAWER "/e`]\nEcho two");
    redirected("Echo [`Echo one >" DRAWER "/e `]\nEcho two");
    redirected("Echo [`Echo one >" DRAWER "/e` end]\nEcho two");
    redirected("Echo [`Echo one >\"" DRAWER "/e\"`]\nEcho two");
    redirected("Echo `Echo one >\"" DRAWER "/e\"`\nEcho two");
    redirected("Echo [`Echo one >>" DRAWER "/old`]\nEcho two");
    redirected("Echo [`Echo one >>\"" DRAWER "/old\"`]\nEcho two");
    redirected("Echo [`" ME "read 0 <" DRAWER "/in`]\nEcho two");
    redirected("Echo [`" ME "read 0 <\"" DRAWER "/in\"`]\nEcho two");
    redirected(ME "read 0 <" DRAWER "/in\nEcho two");
    redirected("Echo [`" ME "said 10 >" DRAWER "/e`]\nEcho two");
    redirected("Set w `Which Dir >" DRAWER "/v`\nEcho \"[$w]\"");
    redirected("If `Echo 1 >" DRAWER "/n` EQ 1\nEcho yes\nElse\nEcho no\nEndIf\nEcho two");
    /* is that Set, or the backtick at the end of the line? */
    redirected("Echo `Echo one >" DRAWER "/e`\nEcho two");
    redirected("Set w [`Which Dir >" DRAWER "/v`]\nEcho \"[$w]\"");
    redirected("Set w one >" DRAWER "/v\nEcho \"[$w]\"");
    redirected("Set >" DRAWER "/v w one\nEcho \"[$w]\"");
    redirected("SetEnv backticks [`Echo one >" DRAWER "/v`]\nEcho \"[$backticks]\"\nUnSetEnv >NIL: backticks");
    return 0;
}
