/*
 * Probe (Phase 294): command files that start each other, deeper than any table of a shell:
 * all of them run, and each goes on behind its Execute.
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

#define ME      "SYS:Tests/Probes/dos/nested "
#include "backticks.h"

#define FILES   "T:nested."

static void put(char *s, WORD n)
{
    char number[3];

    number[0] = (char)('0' + n / 10);
    number[1] = (char)('0' + n % 10);
    number[2] = '\0';
    strcat(s, number);
}

/* file n of depth: starts the next one, then says that it goes on */
static void nest(WORD depth, const char *head, const char *how)
{
    static char name[40], text[200];
    WORD n;

    for (n = 1; n <= depth; n++) {
        strcpy(name, FILES);
        put(name, n);
        strcpy(text, head);
        if (n < depth) {
            strcat(text, how);
            strcat(text, FILES);
            put(text, n + 1);
            strcat(text, "\nEcho NOLINE \"");
            put(text, n);
            strcat(text, " \"\n");
        } else
            strcat(text, "Echo NOLINE \"the last one, back in \"\n");
        write_file(name, text);
        SetProtection((STRPTR)name, FIBF_SCRIPT);
    }
    P_LONG("command files", depth);
    strcpy(text, how);
    strcat(text, FILES "01\nEcho end");
    run("System:", text, text);
    for (n = 1; n <= depth; n++) {
        strcpy(name, FILES);
        put(name, n);
        DeleteFile((STRPTR)name);
    }
}

int main(void)
{
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;
    nest(16, "", "Execute ");
    nest(17, "", "Execute ");
    nest(40, "", "Execute ");
    nest(20, ".key a\n", "Execute ");
    nest(20, "", "");
    return 0;
}
