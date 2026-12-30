/*
 * Probe (Task S21): a command that takes its seglist out of cli_Module keeps it: the
 * shell unloads what is there when the command has ended.  Programs that detach
 * themselves with CreateProc() on their own seglist do so.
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

#define SELF "SYS:Tests/Probes/dos/climodule"
#define NOTE "T:climodule.note"

/* the second program: "keep" or "leave", writes down where its code is */
static int command(BOOL keep)
{
    struct CommandLineInterface *cli = Cli();
    BPTR seg = cli->cli_Module, fh = Open(NOTE, MODE_NEWFILE);

    if (keep)
        cli->cli_Module = 0;
    Write(fh, &seg, sizeof(seg));
    Close(fh);
    return 0;
}

static void run(const char *what)
{
    static char line[80];
    char *d = line;
    const char *s;
    BPTR fh, seg = 0;
    APTR p;

    for (s = SELF " "; *s; )
        *d++ = *s++;
    for (s = what; (*d++ = *s++); )
        ;
    P_LONG(what, SystemTags(line, TAG_DONE));
    fh = Open(NOTE, MODE_OLDFILE);
    Read(fh, &seg, sizeof(seg));
    Close(fh);
    DeleteFile(NOTE);
    /* is its first hunk still somebody's memory? */
    p = seg ? AllocAbs(8, (UBYTE *)BADDR(seg) + 8) : NULL;
    P_LONG("  its code is free", p != NULL);
    if (p)
        FreeMem(p, 8);
    else if (seg)
        UnLoadSeg(seg);
}

int main(int argc, char **argv)
{
    if (argc > 1)
        return command(argv[1][0] == 'k');
    run("leave");
    run("keep");
    return 0;
}
