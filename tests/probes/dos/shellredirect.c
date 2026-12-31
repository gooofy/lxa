/*
 * Probe (Phase 294): where a line of the shell may have its redirection, what is left of
 * the arguments, and SetEnv without a value.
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

#define ME      "SYS:Tests/Probes/dos/shellredirect "
#define DRAWER  "T:redirect.d"
#include "backticks.h"

static void lines(const char *s)
{
    UnLock(CreateDir((STRPTR)DRAWER));
    write_file(DRAWER "/in", "input\n");
    run("System:", s, s);
    show_files();
    DeleteFile((STRPTR)DRAWER);
}

int main(int argc, char **argv)
{
    if (argc > 1) {                     /* one of the commands: its arguments, as they came */
        char *p = (char *)GetArgStr();

        probe_s("(");
        for (; *p && *p != '\n'; p++)
            probe_ch(*p);
        probe_s(")\n");
        return 0;
    }
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;

    /* the blanks around a redirection */
    lines(ME "one >" DRAWER "/e");
    lines(ME "one   >" DRAWER "/e");
    lines(ME "one >" DRAWER "/e  ");
    lines(ME "one >\"" DRAWER "/e\"");
    lines(ME "one  >" DRAWER "/e  two");
    lines(ME ">" DRAWER "/e  one");
    lines(ME "  >" DRAWER "/e  one ");
    lines(ME "one <" DRAWER "/in");
    lines(ME "one <" DRAWER "/in >" DRAWER "/e");
    lines(ME "one <" DRAWER "/in two  >" DRAWER "/e  three");
    lines(ME "one `Echo two` >" DRAWER "/e");

    /* a redirection behind the arguments of the shell's own commands */
    lines("Set w one\nGet w >" DRAWER "/e\nEcho two");
    lines("Set w one\nGet >" DRAWER "/e w\nEcho two");
    lines("SetEnv redirect one\nGetEnv redirect >" DRAWER "/e\nUnSetEnv redirect\nEcho two");
    lines("Set w one\nUnSet w >" DRAWER "/e\nEcho [$w]");
    lines("SetEnv redirect one\nUnSetEnv redirect >" DRAWER "/e\nEcho [$redirect]\nUnSetEnv >NIL: redirect");
    lines("Alias a Echo one\nUnAlias a >" DRAWER "/e\na");
    lines("Prompt x >" DRAWER "/e\nEcho two");
    lines("SetEnv redirect one >" DRAWER "/e\nEcho \"[$redirect]\"\nUnSetEnv redirect");

    /* no value */
    lines("SetEnv redirect\nEcho $RC [$redirect]\nGetEnv redirect\nIf EXISTS ENV:redirect\nEcho there\nEndIf\nUnSetEnv redirect");
    lines("SetEnv redirect one\nSetEnv redirect\nEcho $RC [$redirect]\nUnSetEnv redirect");
    lines("SetEnv redirect \"\"\nEcho $RC [$redirect]\nIf EXISTS ENV:redirect\nEcho there\nEndIf\nUnSetEnv redirect");
    lines("Set w one\nSet w\nEcho $RC [$w]");
    lines("Alias a Echo one\nAlias a\nEcho $RC\na");
    return 0;
}
