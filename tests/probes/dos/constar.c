/*
 * Probe (Task S12e): "*" and "CONSOLE:" are the console of the process
 * (pr_ConsoleTask), here a CON: window: another handle on the same window,
 * which goes with its last handle, whichever that is.  C programs open their
 * stderr like this.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/conunit.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;

static struct InfoData __attribute__((aligned(4))) id;

static struct Window *window_of(BPTR f)
{
    if (!DoPkt(((struct FileHandle *)BADDR(f))->fh_Type, ACTION_DISK_INFO, MKBADDR(&id), 0, 0, 0, 0))
        return NULL;
    return (struct Window *)id.id_VolumeNode;
}

static BOOL is_open(struct Window *wanted)
{
    struct Screen *s;
    struct Window *w;
    BOOL found = FALSE;
    ULONG lock = LockIBase(0);

    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        for (w = s->FirstWindow; w; w = w->NextWindow)
            if (w == wanted)
                found = TRUE;
    UnlockIBase(lock);
    return found;
}

/* the column of the window's cursor */
static LONG column(BPTR f)
{
    if (!window_of(f))
        return -1;
    return ((struct ConUnit *)((struct IOStdReq *)id.id_InUse)->io_Unit)->cu_XCP;
}

static void yes(const char *what, BOOL is)
{
    probe_s("  ");
    probe_s(what);
    probe_s(is ? ": yes\n" : ": no\n");
}

static void with(const char *name, LONG mode)
{
    BPTR con = Open((STRPTR)"CON:10/20/400/80/constar", MODE_NEWFILE), star;
    struct Window *w;

    probe_s(name);
    probe_s(mode == MODE_OLDFILE ? ", MODE_OLDFILE\n" : mode == MODE_NEWFILE ? ", MODE_NEWFILE\n" : ", MODE_READWRITE\n");
    if (!con)
        return;
    w = window_of(con);
    SetConsoleTask(((struct FileHandle *)BADDR(con))->fh_Type);
    star = Open((STRPTR)name, mode);
    yes("opened", star != 0);
    if (star) {
        yes("interactive", IsInteractive(star));
        yes("the same handler", ((struct FileHandle *)BADDR(star))->fh_Type == ((struct FileHandle *)BADDR(con))->fh_Type);
        yes("the same window", window_of(star) == w);
        Write(con, (APTR)"abc", 3);
        Write(star, (APTR)"de", 2);
        probe_s("  column "); probe_dec(column(con)); probe_ch('\n');
        Close(star);
        yes("open after the second handle was closed", is_open(w));
        star = Open((STRPTR)name, mode);
    }
    Close(con);
    if (star) {
        yes("open after the first handle was closed", is_open(w));
        probe_s("  written "); probe_dec(Write(star, (APTR)"f", 1)); probe_ch('\n');
        probe_s("  column "); probe_dec(column(star)); probe_ch('\n');
        Close(star);
    }
    Delay(10);
    yes("open after the last handle was closed", is_open(w));
}

int main(void)
{
    struct MsgPort *old = GetConsoleTask();

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    with("*", MODE_OLDFILE);
    with("*", MODE_NEWFILE);
    with("*", MODE_READWRITE);
    with("CONSOLE:", MODE_OLDFILE);
    with("console:x", MODE_NEWFILE);
    SetConsoleTask(old);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
