/*
 * Probe (Task S12j): the variables and aliases of the shell that starts it reach a
 * new shell (NewShell), a command file (Execute) and one in the background (Run),
 * and what NP_CopyVars does to System(), also with SYS_Asynch.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <clib/dos_protos.h>
#include "probe.h"

static void show_out(void)
{
    static char b[200];
    BPTR f = Open("T:newshellvars.out", MODE_OLDFILE);
    LONG n = f ? Read(f, b, sizeof(b) - 1) : -1;

    if (f)
        Close(f);
    b[n > 0 ? n : 0] = 0;
    probe_s(n < 0 ? "no output\n" : b);
    DeleteFile("T:newshellvars.out");
}

static void copy_vars(const char *line, ULONG tag, ULONG value, BOOL asynch)
{
    BPTR in = Open("NIL:", MODE_OLDFILE), out = Open("NIL:", MODE_NEWFILE);

    probe_s("-- System(), ");
    probe_s(tag == TAG_IGNORE ? "no tag" : value ? "NP_CopyVars TRUE" : "NP_CopyVars FALSE");
    probe_s(asynch ? ", SYS_Asynch\n" : "\n");
    P_LONG("rc", SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, SYS_Asynch, asynch,
                            tag, value, TAG_DONE));
    if (asynch)
        Delay(50);
    else
    {
        Close(in);
        Close(out);
    }
    show_out();
}

static void shell(const char *line, LONG wait)
{
    BPTR in = Open("NIL:", MODE_OLDFILE), out = Open("NIL:", MODE_NEWFILE);

    P_SECTION(line);
    P_LONG("rc", SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, TAG_DONE));
    Close(in);
    Close(out);
    if (wait)
        Delay(wait);
    show_out();
}

int main(void)
{
    static const char script[] = "Echo >T:newshellvars.out \"number $number\"\n"
                                 "say alias\nSet number 43\nEndCLI >NIL:\n";
    BPTR f = Open("T:newshellvars.script", MODE_NEWFILE);
    int i;

    if (!f)
        return 20;
    Write(f, (APTR)script, sizeof(script) - 1);
    Close(f);
    SetVar("number", "42", -1, GVF_LOCAL_ONLY);
    SetVar("say", "Echo >>T:newshellvars.out", -1, GVF_LOCAL_ONLY | LV_ALIAS);
    shell("Execute T:newshellvars.script", 0);
    shell("Run >NIL: Execute T:newshellvars.script", 100);
    shell("NewShell CON:0/20/200/60/new FROM T:newshellvars.script", 150);
    DeleteFile("T:newshellvars.script");
    for (i = 0; i < 2; i++)
    {
        const char *line = i ? "say alias" : "Echo >T:newshellvars.out \"number $number\"";

        P_SECTION(line);
        copy_vars(line, TAG_IGNORE, 0, FALSE);
        copy_vars(line, NP_CopyVars, TRUE, FALSE);
        copy_vars(line, NP_CopyVars, FALSE, FALSE);
        copy_vars(line, TAG_IGNORE, 0, TRUE);
        copy_vars(line, NP_CopyVars, FALSE, TRUE);
    }
    DeleteVar("number", GVF_LOCAL_ONLY);
    DeleteVar("say", GVF_LOCAL_ONLY | LV_ALIAS);
    return 0;
}
