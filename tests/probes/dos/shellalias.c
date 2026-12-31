/*
 * Probe (Phase 294): backticks and redirections in a line whose command is an alias, and
 * what becomes of them without T:.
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

#define ME      "SYS:Tests/Probes/dos/shellalias "
#define DRAWER  "T:shellalias.d"
#define OUTFILE "RAM:shellalias.out"
#include "backticks.h"

static void lines(const char *s)
{
    UnLock(CreateDir((STRPTR)DRAWER));
    run("System:", s, s);
    show_files();
    DeleteFile((STRPTR)DRAWER);
}

int main(int argc, char **argv)
{
    BPTR t;

    if (argc > 1) {                     /* one of the commands: its return code */
        LONG rc = 0;

        PutStr((STRPTR)"said\n");
        StrToLong((STRPTR)argv[1], &rc);
        return rc;
    }
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;

    lines("Alias s Set\ns w `Which Dir >" DRAWER "/v`\nEcho \"[$w]\"");
    lines("Alias s Set\ns w one >" DRAWER "/v\nEcho \"[$w]\"");
    lines("Alias s SetEnv\ns aliased `Echo one >" DRAWER "/v`\nEcho \"[$aliased]\"\nUnSetEnv aliased");
    lines("Alias a Alias\na b Echo `Echo one` >" DRAWER "/v\nb");
    lines("Alias b Echo `Echo one` >" DRAWER "/v\nb");
    lines("Run >NIL: Echo `Echo one` >" DRAWER "/v\nWait 1");
    lines("Alias r Run\nr >NIL: Echo `Echo one` >" DRAWER "/v\nWait 1");
    lines("Alias r Run >NIL:\nr Echo `Echo one` >" DRAWER "/v\nWait 1");
    lines("Alias e Echo `Echo one >" DRAWER "/v` two\ne");
    lines("Alias e Echo [] `Echo one`\ne >" DRAWER "/v two");
    lines("Alias e Echo [] `Echo one`\ne `Echo two`");
    lines("Alias e Set\ne >" DRAWER "/v w `" ME "10`\nEcho two");
    lines("Set >" DRAWER "/v w `" ME "10`\nEcho two");

    lines("Run >" DRAWER "/v Echo `" ME "10`\nEcho two");
    lines("Alias >" DRAWER "/v e Echo `" ME "10`\nEcho two");
    lines("SetEnv >" DRAWER "/v aliased `" ME "10`\nEcho two");
    lines("Alias e Echo said >" DRAWER "/v\ne one\nEcho two");

    /* what looks like a redirection in the text that the backticks yield */
    lines("Echo `Echo \"one >" DRAWER "/v\"`");
    lines("Alias e Echo\ne `Echo \"one >" DRAWER "/v\"`");
    lines("Alias e Echo said\ne `Echo \"one >" DRAWER "/v\"`");
    lines("Alias e Echo >" DRAWER "/a\ne `Echo \"one >" DRAWER "/v\"`");
    lines("Alias e Echo said >" DRAWER "/a\ne `Echo one`");
    lines("Alias e Echo [] said\ne `Echo \"one >" DRAWER "/v\"`");
    lines("Alias e Echo >" DRAWER "/a []\ne `Echo \"one >" DRAWER "/v\"`");
    lines("Alias e Echo\ne >" DRAWER "/a `Echo \"one >" DRAWER "/v\"`");

    /* no T: */
    t = Lock((STRPTR)"T:", SHARED_LOCK);
    AssignLock((STRPTR)"T", 0);
    run("no T:", "Echo [`Echo one`]", "Echo [`Echo one`]\nEcho two");
    AssignLock((STRPTR)"T", t);
    return 0;
}
