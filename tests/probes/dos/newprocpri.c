/*
 * Probe: the priority of a new process: its creator's, unless NP_Priority says
 * otherwise, for CreateNewProc(), for the shell of System(), and for the ones
 * that the commands Run and NewShell start.
 */
#include <string.h>
#include <exec/execbase.h>
#include <exec/ports.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

struct Told {
    struct MsgPort port;            /* only to be found by its name */
    struct Task   *main;
    volatile LONG  pri;
};

static char port_name[] = "newprocpri";

static void tell(void)
{
    struct Told *t;

    Forbid();
    t = (struct Told *)FindPort((STRPTR)port_name);
    if (t)
    {
        t->pri = FindTask(NULL)->tc_Node.ln_Pri;
        Signal(t->main, SIGBREAKF_CTRL_F);
    }
    Permit();
}

static void show(const char *what, struct Told *t, BOOL ok)
{
    probe_s("  ");
    probe_s(what);
    if (ok)
    {
        Wait(SIGBREAKF_CTRL_F);
        probe_s(": ");
        probe_dec(t->pri);
        probe_s("\n");
    }
    else
        probe_s(": not started\n");
    Delay(5);                       /* until it has ended */
}

int main(int argc, char **argv)
{
    static const BYTE pris[] = { 0, 5, 1, -3 };
    static struct Told told;
    static char self[256], command[300], run[320], script[] = "T:newprocpri";
    struct Task *me = FindTask(NULL);
    BYTE old = me->tc_Node.ln_Pri;
    BPTR fh;
    WORD i;

    if (argc > 1)
    {
        tell();
        return 0;
    }
    GetProgramName((STRPTR)self, sizeof(self));
    strcpy(command, "\"");
    strcat(command, self);
    strcat(command, "\" child");
    strcpy(run, "Run >NIL: ");
    strcat(run, command);
    fh = Open((STRPTR)script, MODE_NEWFILE);
    if (!fh)
        return 20;
    FPuts(fh, (STRPTR)command);
    FPuts(fh, (STRPTR)"\nEndCLI\n");
    Close(fh);
    told.port.mp_Node.ln_Name = port_name;
    told.port.mp_Flags = PA_IGNORE;
    told.main = me;
    AddPort(&told.port);

    for (i = 0; i < 4; i++)
    {
        SetTaskPri(me, pris[i]);
        probe_s("creator ");
        probe_dec(pris[i]);
        probe_s("\n");
        show("CreateNewProc", &told, CreateNewProcTags(NP_Entry, (ULONG)tell, TAG_DONE) != NULL);
        show("CreateNewProc, NP_Priority 2", &told,
             CreateNewProcTags(NP_Entry, (ULONG)tell, NP_Priority, 2, TAG_DONE) != NULL);
        show("CreateNewProc, NP_Priority 0", &told,
             CreateNewProcTags(NP_Entry, (ULONG)tell, NP_Priority, 0, TAG_DONE) != NULL);
        show("System", &told, SystemTagList((STRPTR)command, NULL) == 0);
        show("System, NP_Priority 2", &told, SystemTags((STRPTR)command, NP_Priority, 2, TAG_DONE) == 0);
        show("System, asynchronous", &told,
             SystemTags((STRPTR)command, SYS_Asynch, TRUE, SYS_Input, (ULONG)Open((STRPTR)"NIL:", MODE_OLDFILE),
                        SYS_Output, (ULONG)Open((STRPTR)"NIL:", MODE_OLDFILE), TAG_DONE) == 0);
        show("Execute", &told, Execute((STRPTR)command, 0, 0) != 0);
        show("System(\"Run ...\")", &told, SystemTagList((STRPTR)run, NULL) == 0);
        show("System(\"NewShell ...\")", &told,
             SystemTagList((STRPTR)"NewShell CON:0/20/200/60/newprocpri FROM T:newprocpri", NULL) == 0);
    }
    SetTaskPri(me, old);
    RemPort(&told.port);
    DeleteFile((STRPTR)script);
    return 0;
}
