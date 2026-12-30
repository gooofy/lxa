/*
 * Probe (Task S12e): the console (pr_ConsoleTask) of a new process.  The
 * starter's console is window A, its input NIL: (that of the harness is not the same on
 * both systems), the other handles given are window B.
 *
 * The probe starts copies of itself; their argument is the port of window A.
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

static char result[] = "T:probe-contask";
static char from[] = "T:probe-contask.from";
static char self[256], command[300], script[320];
static struct MsgPort *port_a, *port_b, *volatile seen;
static struct Task *starter;

static void put(BPTR f, const char *s)
{
    LONG n = 0;
    while (s[n])
        n++;
    Write(f, (APTR)s, n);
}

static struct MsgPort *port_of(BPTR f)
{
    return f ? ((struct FileHandle *)BADDR(f))->fh_Type : NULL;
}

/* in a copy started from a command line */
static void child(ULONG a)
{
    struct MsgPort *c = GetConsoleTask();
    BPTR f = Open((STRPTR)result, MODE_NEWFILE);

    if (f) {
        put(f, !c ? "none" : (ULONG)c == a ? "A" : c == port_of(Input()) || c == port_of(Output()) ? "B" : "another");
        put(f, "\n");
        Close(f);
    }
}

static void show(const char *what)
{
    char buffer[40];
    BPTR f = 0;
    LONG n, wait;

    for (wait = 0; wait < 100 && !(f = Open((STRPTR)result, MODE_OLDFILE)); wait++)
        Delay(5);
    Delay(10);
    probe_s(what);
    probe_s(": ");
    n = f ? Read(f, buffer, sizeof(buffer) - 1) : 0;
    buffer[n < 0 ? 0 : n] = 0;
    probe_s(n > 0 ? buffer : "no answer\n");
    if (f)
        Close(f);
    DeleteFile((STRPTR)result);
}

static void entry(void)
{
    seen = GetConsoleTask();
    Signal(starter, SIGBREAKF_CTRL_F);
}

static void process(const char *what, Tag tag, ULONG data, Tag tag2, ULONG data2)
{
    seen = (struct MsgPort *)1;
    probe_s(what);
    if (CreateNewProcTags(NP_Entry, (ULONG)entry, NP_Name, (ULONG)"contask child", tag, data, tag2, data2, TAG_END)) {
        Wait(SIGBREAKF_CTRL_F);
        probe_s(!seen ? ": none\n" : seen == port_a ? ": A\n" : seen == port_b ? ": B\n" : ": another\n");
    } else
        probe_s(": not started\n");
}

static BPTR nil(void)
{
    return Open((STRPTR)"NIL:", MODE_OLDFILE);
}

int main(int argc, char **argv)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct MsgPort *old = GetConsoleTask();
    BPTR a, b, f, in = me->pr_CIS;
    ULONG v = 0;
    char *p, *q;
    int i;

    if (argc > 1) {
        for (p = argv[1]; *p; p++)
            v = v * 16 + (*p - 'a');
        child(v);
        return 0;
    }
    starter = (struct Task *)me;
    if (!GetProgramName((STRPTR)self, sizeof(self)))
        return 20;
    a = Open((STRPTR)"CON:0/20/300/60/contask A", MODE_NEWFILE);
    b = Open((STRPTR)"CON:300/20/300/60/contask B", MODE_NEWFILE);
    if (!a || !b)
        return 20;
    port_a = port_of(a);
    port_b = port_of(b);
    SetConsoleTask(port_a);
    me->pr_CIS = nil();
    for (p = command, q = self; *q; )
        *p++ = *q++;
    *p++ = ' ';
    for (i = 28; i >= 0; i -= 4)
        *p++ = 'a' + (((ULONG)port_a >> i) & 15);
    *p = 0;

    SystemTags((STRPTR)command, TAG_END);
    show("System()");
    SystemTags((STRPTR)command, SYS_Input, b, SYS_Output, f = nil(), TAG_END);
    Close(f);
    show("System(), input B");
    SystemTags((STRPTR)command, SYS_Input, f = nil(), SYS_Output, b, TAG_END);
    Close(f);
    show("System(), output B");
    SystemTags((STRPTR)command, SYS_Input, b, SYS_Output, 0, TAG_END);
    show("System(), input B, output 0");
    Execute((STRPTR)command, 0, b);
    show("Execute(), output B");
    SystemTags((STRPTR)command, SYS_Input, f = Open((STRPTR)"CON:300/90/300/60/contask C", MODE_NEWFILE),
               SYS_Output, 0, SYS_Asynch, TRUE, TAG_END);
    show("System(), asynchronous, input a window");

    SystemTags((STRPTR)command, NP_ConsoleTask, (ULONG)port_b, TAG_END);
    show("System(), NP_ConsoleTask B");
    SystemTags((STRPTR)command, SYS_Input, b, NP_ConsoleTask, (ULONG)port_a, TAG_END);
    show("System(), input B, NP_ConsoleTask A");
    for (p = script, q = "Run >NIL: "; *q; )
        *p++ = *q++;
    for (q = command; (*p++ = *q++); )
        ;
    SystemTags((STRPTR)script, SYS_Input, b, TAG_END);
    show("Run, in a shell with input B");
    Execute((STRPTR)script, 0, b);
    show("Run, with Execute()");

    f = Open((STRPTR)from, MODE_NEWFILE);
    if (f) {
        put(f, command);
        put(f, "\nEndCLI\n");
        Close(f);
    }
    SystemTags((STRPTR)"NewShell \"CON:0/90/300/60/contask shell\" FROM T:probe-contask.from", TAG_END);
    show("NewShell");
    SystemTags((STRPTR)"NewCLI \"CON:0/90/300/60/contask shell\" FROM T:probe-contask.from", TAG_END);
    show("NewCLI");
    DeleteFile((STRPTR)from);

    process("process", TAG_IGNORE, 0, TAG_IGNORE, 0);
    process("process, NP_Input B", NP_Input, b, NP_CloseInput, FALSE);
    process("process, NP_ConsoleTask B", NP_ConsoleTask, (ULONG)port_b, TAG_IGNORE, 0);
    process("process, NP_ConsoleTask 0", NP_ConsoleTask, 0, TAG_IGNORE, 0);

    SetConsoleTask(old);
    Close(me->pr_CIS);
    me->pr_CIS = in;
    Close(a);
    Close(b);
    return 0;
}
