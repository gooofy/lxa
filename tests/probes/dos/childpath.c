/*
 * Probe (Task S21): a process with a CLI gets a path of its own: what the child adds
 * or removes does not change its creator's, and it goes with the child.  NP_Path
 * gives it another one, which then is the child's.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

struct entry { BPTR next, lock; };

static struct Task *g_me;
static BPTR g_first, g_lock;
static LONG g_count;

static LONG count(BPTR path)
{
    struct entry *e;
    LONG n = 0;

    for (e = BADDR(path); e && n < 100; e = BADDR(e->next))
        n++;
    return n;
}

static void child(void)
{
    struct CommandLineInterface *cli = Cli();

    g_first = cli->cli_CommandDir;
    g_lock = g_first ? ((struct entry *)BADDR(g_first))->lock : 0;
    g_count = count(g_first);
    Signal(g_me, SIGBREAKF_CTRL_E);
}

static BPTR entry(const char *dir)
{
    struct entry *e = AllocVec(sizeof(*e), MEMF_PUBLIC | MEMF_CLEAR);
    e->lock = Lock((STRPTR)dir, SHARED_LOCK);
    return MKBADDR(e);
}

static void start(const char *what, struct TagItem *more)
{
    struct CommandLineInterface *cli = Cli();
    struct entry *own = BADDR(cli->cli_CommandDir);

    P_SECTION(what);
    if (!CreateNewProcTags(NP_Entry, (ULONG)child, NP_Cli, TRUE, NP_Name, (ULONG)"child", TAG_MORE, (ULONG)more))
    {
        probe_s("no process\n");
        return;
    }
    Wait(SIGBREAKF_CTRL_E);
    Delay(10);
    P_LONG("directories of the child", g_count);
    P_LONG("the creator's list", g_first && g_first == cli->cli_CommandDir);
    P_LONG("the creator's lock", g_first && own && g_lock == own->lock);
    P_LONG("the creator's directories", count(cli->cli_CommandDir));
}

static void script(const char *text)
{
    static char buf[1000];
    BPTR in = Open("NIL:", MODE_OLDFILE), out = Open("T:childpath.out", MODE_NEWFILE), fh;
    const char *end = text;
    LONG n;

    while (*end)
        end++;
    fh = Open("T:childpath.script", MODE_NEWFILE);
    Write(fh, (APTR)text, end - text);
    Close(fh);
    SystemTags("Execute T:childpath.script", SYS_Input, in, SYS_Output, out, TAG_DONE);
    Close(in);
    Close(out);
    fh = Open("T:childpath.out", MODE_OLDFILE);
    n = Read(fh, buf, sizeof(buf) - 1);
    Close(fh);
    buf[n > 0 ? n : 0] = 0;
    probe_s(buf);
    DeleteFile("T:childpath.out");
    DeleteFile("T:childpath.script");
}

int main(void)
{
    static struct TagItem none[] = {{TAG_DONE}}, path[] = {{NP_Path, 0}, {TAG_DONE}};
    struct CommandLineInterface *cli = Cli();
    BPTR old = cli->cli_CommandDir;

    g_me = FindTask(NULL);
    cli->cli_CommandDir = 0;
    start("no path", none);
    cli->cli_CommandDir = entry("C:");
    ((struct entry *)BADDR(cli->cli_CommandDir))->next = entry("S:");
    start("a path of two", none);
    path[0].ti_Data = entry("L:");
    start("NP_Path", path);
    path[0].ti_Data = 0;
    start("NP_Path 0", path);
    P_SECTION("System()");
    script("Path T: ADD\nPath\n");
    P_LONG("the creator's directories", count(cli->cli_CommandDir));
    script("Path C: S: REMOVE\nPath\n");
    P_LONG("the creator's directories", count(cli->cli_CommandDir));
    P_SECTION("Run");
    script("Path T: ADD\nRun >NIL: Wait 0\nWait 1\nRun >NIL: Execute T:nothing\nWait 1\nPath\n");
    FreeVec(BADDR(((struct entry *)BADDR(cli->cli_CommandDir))->next));
    FreeVec(BADDR(cli->cli_CommandDir));
    cli->cli_CommandDir = old;
    return 0;
}
