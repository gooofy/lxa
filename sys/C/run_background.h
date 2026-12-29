/*
 * What Run does, for the shell's own Run and C:Run.
 *
 * As on AmigaOS 3.1 a new background CLI process is started for the command
 * line (an asynchronous System()), and that CLI loads and runs the command, not
 * the shell that ran Run (Phase 237d: Fish Wicon deletes its port while its
 * copy is still being loaded).  The command writes to the console, even when
 * Run's own output is redirected to a file; with >NIL: it has no console
 * (probe dos/nocon).
 */
#include "lxa_dostags.h"

/* SystemTagList()'s result */
static LONG run_background(const char *command)
{
    BPTR own = Output();
    BOOL silent = !own || !((struct FileHandle *)BADDR(own))->fh_Type;
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    BPTR out = Open(silent ? (STRPTR)"NIL:" : (STRPTR)"CONSOLE:", MODE_NEWFILE);
    struct TagItem tags[] = {
        { SYS_Input, (ULONG)in },
        { SYS_Output, (ULONG)out },
        { SYS_Asynch, TRUE },
        { NP_StackSize, 8192 },
        { LXA_SYS_ConsoleTask, silent ? 0 : (ULONG)GetConsoleTask() },
        { TAG_DONE, 0 }
    };
    LONG rc = SystemTagList((STRPTR)command, tags);

    if (rc == -1) {
        if (in)
            Close(in);
        if (out)
            Close(out);
    }
    return rc;
}
