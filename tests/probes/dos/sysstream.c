/*
 * Probe (Task S21): input, output and console of what System() and Execute() start:
 * the starter's console (none or window A) and input (NIL:, a file or window B), with
 * the tags or arguments absent, 0 and a handle.  The starter's output is a file.
 *
 * One line per call; the program that is started leaves what it finds in its starter.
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

#define SELF    "SYS:Tests/Probes/dos/sysstream x"
#define ABSENT  -1      /* the tag */
enum { NONE, NILDEV, FILE_, WINDOW, WINDOW_A };

static const char *const kinds[] = { "0", "NIL:", "file", "B", "A" };

static struct starter
{
    struct MsgPort port;                /* public, never gets a message */
    struct MsgPort *a, *b;              /* of the windows */
    BPTR in, out;                       /* what the starter has */
    volatile UBYTE found[3];            /* input, output, console */
    volatile BOOL own[2];               /* the starter's very handle */
} g;

static struct MsgPort *port_of(BPTR f)
{
    return f ? ((struct FileHandle *)BADDR(f))->fh_Type : NULL;
}

/* any port that is no window's is a file system's: FILE_ */
static UBYTE kind_of(struct starter *s, struct MsgPort *port)
{
    return !port ? NILDEV : port == s->a ? WINDOW_A : port == s->b ? WINDOW : FILE_;
}

static int child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct starter *s = (struct starter *)FindPort((STRPTR)"sysstream");

    if (!s)
        return 20;
    s->found[0] = me->pr_CIS ? kind_of(s, port_of(me->pr_CIS)) : NONE;
    s->found[1] = me->pr_COS ? kind_of(s, port_of(me->pr_COS)) : NONE;
    s->found[2] = me->pr_ConsoleTask ? kind_of(s, me->pr_ConsoleTask) : NONE;
    s->own[0] = me->pr_CIS == s->in;
    s->own[1] = me->pr_COS == s->out;
    Signal(s->port.mp_SigTask, SIGBREAKF_CTRL_E);
    return 0;
}

static struct TagItem more[] = { { TAG_IGNORE, 0 }, { TAG_DONE, 0 } };

static BPTR handle(int kind)
{
    struct MsgPort *old;
    BPTR f;

    switch (kind)
    {
        case NILDEV:
            return Open((STRPTR)"NIL:", MODE_NEWFILE);
        case FILE_:                     /* nothing is written to it */
            return Open((STRPTR)"S:Startup-Sequence", MODE_OLDFILE);
        case WINDOW:
            old = SetConsoleTask(g.b);
            f = Open((STRPTR)"*", MODE_OLDFILE);
            SetConsoleTask(old);
            return f;
    }
    return 0;
}

/* the starter's streams are only there for the call: the probe prints.  Each call
 * has new ones, because an asynchronous System() may close them (3.1 hung otherwise). */
static BPTR my_in, my_out;
static int g_mine;

static void swap(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);

    g.in = handle(g_mine);
    g.out = handle(FILE_);
    my_in = me->pr_CIS;
    my_out = me->pr_COS;
    me->pr_CIS = g.in;
    me->pr_COS = g.out;
}

static void answer(LONG rc)
{
    struct Process *me = (struct Process *)FindTask(NULL);

    me->pr_CIS = my_in;
    me->pr_COS = my_out;
    if (rc)
    {
        P_LONG("result", rc);
        return;
    }
    Wait(SIGBREAKF_CTRL_E);
    probe_s(kinds[g.found[0]]);
    probe_s(g.own[0] ? "=, " : ", ");
    probe_s(kinds[g.found[1]]);
    probe_s(g.own[1] ? "=, " : ", ");
    probe_s(g.found[2] ? kinds[g.found[2]] : "none");
    probe_ch('\n');
}

static void what(const char *name, int in, int out)
{
    probe_s(name);
    probe_s(in == ABSENT ? "-" : kinds[in]);
    probe_s(" ");
    probe_s(out == ABSENT ? "-" : kinds[out]);
    probe_s(": ");
}

static void sys(int in, int out, BOOL asynch)
{
    BPTR i = handle(in), o = out == ABSENT ? 0 : handle(out);
    LONG rc;

    what(asynch ? "  asynch " : "  System ", in, out);
    swap();
    rc = SystemTags((STRPTR)SELF, in == ABSENT ? TAG_IGNORE : SYS_Input, i, out == ABSENT ? TAG_IGNORE : SYS_Output, o,
                    SYS_Asynch, asynch, TAG_MORE, (ULONG)more);
    answer(rc);
    if (!asynch || in != ABSENT)
        Close(g.in);
    if (!asynch || out != ABSENT)
        Close(g.out);
    if (asynch && !rc)
        return;
    if (i)
        Close(i);
    if (o)
        Close(o);
}

static void execute(int in, int out)
{
    BPTR i = in == FILE_ ? Open((STRPTR)"T:sysstream.3", MODE_OLDFILE) : handle(in);
    BPTR o = out == ABSENT ? 0 : handle(out);

    what("  Execute ", in, out);
    swap();
    answer(!Execute((STRPTR)SELF, i, o));
    Close(g.in);
    Close(g.out);
    if (i)
        Close(i);
    if (o)
        Close(o);
}

int main(int argc, char **argv)
{
    static const signed char inputs[] = { ABSENT, NONE, NILDEV, FILE_, WINDOW }, outputs[] = { ABSENT, NONE, FILE_ };
    struct Process *me = (struct Process *)FindTask(NULL);
    struct MsgPort *console = me->pr_ConsoleTask;
    BPTR a, b;
    int with, mine, i, o;

    if (argc > 1)
        return child();

    a = Open((STRPTR)"CON:0/20/300/60/sysstream A", MODE_NEWFILE);
    b = Open((STRPTR)"CON:300/20/300/60/sysstream B", MODE_NEWFILE);
    if (!a || !b)
        return 20;
    Close(Open((STRPTR)"T:sysstream.3", MODE_NEWFILE));
    g.port.mp_Node.ln_Type = NT_MSGPORT;
    g.port.mp_Node.ln_Name = "sysstream";
    g.port.mp_SigTask = me;
    g.port.mp_Flags = PA_IGNORE;
    g.a = port_of(a);
    g.b = port_of(b);
    AddPort(&g.port);
    probe_s("input and output given (-: no tag): input, output, console found (=: the starter's handle)\n");
    for (with = 0; with < 2; with++)
        for (mine = NILDEV; mine <= WINDOW; mine++)
        {
            probe_s(with ? "console A, input " : "no console, input ");
            probe_s(kinds[mine]);
            probe_ch('\n');
            me->pr_ConsoleTask = with ? g.a : NULL;
            g_mine = mine;
            for (i = 0; i < 5; i++)
                for (o = 0; o < 3; o++)
                {
                    sys(inputs[i], outputs[o], FALSE);
                    sys(inputs[i], outputs[o], TRUE);
                }
            for (i = 1; i < 4; i++)
                for (o = 1; o < 3; o++)
                    execute(inputs[i], outputs[o]);
        }
    g_mine = NILDEV;
    for (with = 0; with < 2; with++)
    {
        probe_s(with ? "console A, NP_ConsoleTask B\n" : "console A, NP_ConsoleTask 0\n");
        more[0].ti_Tag = NP_ConsoleTask;
        more[0].ti_Data = with ? (ULONG)g.b : 0;
        for (i = 0; i < 5; i++)
            sys(inputs[i], NONE, FALSE);
        sys(NONE, NONE, TRUE);
    }
    RemPort(&g.port);
    me->pr_ConsoleTask = console;
    Delay(25);
    Close(a);
    Close(b);
    DeleteFile((STRPTR)"T:sysstream.3");
    return 0;
}
