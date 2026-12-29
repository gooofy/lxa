/*
 * Probe (Task S12e): "*" in a process whose console was a CON: window that is
 * closed: a handle that is no console.  3.1 leaves the freed port in it, so
 * what Write() returns there is by chance and not shown.  A process of its own
 * does it, since that may never return.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static struct Task *starter;
static volatile LONG stage, opened, interactive;

static void entry(void)
{
    BPTR f;

    f = Open((STRPTR)"*", MODE_NEWFILE);
    opened = f != 0;
    stage = 1;
    if (f) {
        interactive = IsInteractive(f);
        stage = 2;
        Write(f, (APTR)"x\n", 2);
        stage = 3;
        Close(f);
        stage = 4;
    }
    Signal(starter, SIGBREAKF_CTRL_F);
}

int main(void)
{
    BPTR window = Open((STRPTR)"CON:0/20/400/60/gonecon", MODE_NEWFILE);
    struct MsgPort *port;
    LONG wait;

    if (!window)
        return 20;
    starter = FindTask(NULL);
    port = ((struct FileHandle *)BADDR(window))->fh_Type;
    Close(window);
    Delay(25);
    if (!CreateNewProcTags(NP_Entry, (ULONG)entry, NP_Name, (ULONG)"gonecon child",
                           NP_ConsoleTask, (ULONG)port, TAG_END))
        return 20;
    for (wait = 0; wait < 30 && !(SetSignal(0, 0) & SIGBREAKF_CTRL_F); wait++)
        Delay(5);
    if (wait == 30)
        P_LONG("not back after 3 seconds, stage", stage);
    P_LONG("opened", opened);
    P_LONG("interactive", interactive);
    return 0;
}
