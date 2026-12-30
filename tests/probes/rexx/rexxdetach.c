/*
 * Probe (Task S21): RexxMast started without Run lets the script go on, because the
 * REXX port belongs to a process of its own; what that process is, and what Ctrl-C
 * does to it.  (Its stack has 2048 bytes on 3.1; not shown, lxa's code needs more.)
 */
#include "rexxprobe.h"
#include <dos/dosextens.h>

#define OUTFILE "T:rexxdetach.out"

static void script(const char *text)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    BPTR out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc;

    write_file("T:rexxdetach.start", text);
    rc = SystemTags((STRPTR)"Execute T:rexxdetach.start", SYS_Input, in, SYS_Output, out, TAG_DONE);
    Close(in); Close(out);
    P_LONG("script", rc);
    P_FILE("  out", OUTFILE);
    DeleteFile((STRPTR)OUTFILE);
    DeleteFile((STRPTR)"T:rexxdetach.start");
}

static void owner(void)
{
    struct MsgPort *p;
    struct Process *pr = NULL;

    Forbid();
    if ((p = FindPort((STRPTR)"REXX")))
        pr = (struct Process *)p->mp_SigTask;
    Permit();
    if (!pr) {
        probe_s("no REXX port\n");
        return;
    }
    P_STR("process", pr->pr_Task.tc_Node.ln_Name);
    P_LONG("priority", pr->pr_Task.tc_Node.ln_Pri);
    P_LONG("CLI", pr->pr_CLI != 0);
    P_LONG("task number", pr->pr_TaskNum != 0);
    P_LONG("input", pr->pr_CIS != 0);
    P_LONG("output", pr->pr_COS != 0);
    P_LONG("console", pr->pr_ConsoleTask != NULL);
    P_LONG("current directory", pr->pr_CurrentDir != 0);
    P_LONG("home directory", pr->pr_HomeDir != 0);
}

/* does Status show it? */
static void in_cli_table(void)
{
    struct MsgPort *p;
    LONG i, n = 0;

    Forbid();
    if ((p = FindPort((STRPTR)"REXX")))
        for (i = 1; i <= MaxCli(); i++)
            if (FindCliProc(i) == (struct Process *)p->mp_SigTask)
                n = 1;
    Permit();
    P_LONG("in the table of CLIs", n);
}

static void last_line(const char *name)
{
    static char buf[512];
    BPTR fh = Open((STRPTR)name, MODE_OLDFILE);
    LONG n = Read(fh, buf, sizeof(buf) - 1), i;

    Close(fh);
    if (n > 0 && buf[n - 1] == '\n')
        n--;
    buf[n > 0 ? n : 0] = 0;
    for (i = n; i > 0 && buf[i - 1] != '\n'; i--)
        ;
    P_STR("it says", buf + i);
}

static void ctrl_c(void)
{
    struct MsgPort *p;

    Forbid();
    if ((p = FindPort((STRPTR)"REXX")))
        Signal(p->mp_SigTask, SIGBREAKF_CTRL_C);
    Permit();
    Delay(50);
    P_LONG("REXX port after Ctrl-C", find_port("REXX") != NULL);
}

int main(void)
{
    /* if RexxMast keeps the script waiting, this ends it: on 3.1 it ends the one
     * that the first two sections use */
    write_file("T:rexxdetach.stop", "Wait 5\nSYS:Rexxc/RXC\n");
    P_SECTION("without Run");
    script("Run >NIL: Execute T:rexxdetach.stop\nSYS:System/RexxMast >NIL:\n"
           "SYS:Rexxc/RX \"say 6*7\"\n");
    owner();
    ctrl_c();
    script("SYS:Rexxc/RX \"say 7*8\"\n");
    P_SECTION("a second one");
    script("SYS:System/RexxMast >T:rexxdetach.text\n");
    last_line("T:rexxdetach.text");     /* above it 3.1's names the author of ARexx */
    wait_port("REXX", FALSE);
    P_SECTION("another priority, a path");
    write_file("T:rexxdetach.text", "found\n");
    script("ChangeTaskPri 2\nCopy C:Type T:rexxtype\nPath T: ADD\nSYS:System/RexxMast >NIL:\n"
           "SYS:Rexxc/RX \"trace off; address command 'rexxtype T:rexxdetach.text'\"\nPath T: REMOVE\n"
           "SYS:Rexxc/RX \"trace off; address command 'rexxtype T:rexxdetach.text'\"\n");
    owner();
    in_cli_table();
    /* the path is that of the shell in which RX runs */
    script("Path T: ADD\nSYS:Rexxc/RX \"trace off; address command 'rexxtype T:rexxdetach.text'\"\n");
    DeleteFile((STRPTR)"T:rexxtype");
    DeleteFile((STRPTR)"T:rexxdetach.text");
    stop_rexxmast();
    P_SECTION("with Run");
    script("Run >NIL: SYS:System/RexxMast >NIL:\nWait 1\nSYS:Rexxc/RX \"say 8*9\"\n");
    owner();
    stop_rexxmast();
    owner();
    DeleteFile((STRPTR)"T:rexxdetach.stop");
    return 0;
}
