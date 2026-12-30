/*
 * Probe (Task S24): the user closes a console's window while somebody waits in
 * WaitForChar(), or in a packet after the last Close().  He goes on at once,
 * whatever his priority and whatever the moment, and no window is left.
 */
#include "conopen.h"
#include <dos/dostags.h>

static BPTR con;
static struct MsgPort *port;
static volatile LONG started, done;
static LONG action;                     /* 0: WaitForChar() with the handle open */

static void waiter(void)
{
    static char b[8];

    started = 1;
    if (!action)
        WaitForChar(con, 3000000);
    else if (action == ACTION_READ)
        DoPkt(port, action, 0, (LONG)b, sizeof(b), 0, 0);
    else
        DoPkt(port, action, 3000000, 0, 0, 0, 0);
    Forbid();
    done = 1;
}

static void close_window(void)
{
    struct Window *w = new_window();

    if (w)
        click_close(w);
}

/* the click comes at `moments` different times of a frame */
static void sweep(const char *spec, const char *what, LONG act, LONG pri, WORD moments)
{
    WORD k, i;
    LONG waits = 0, left = 0;
    volatile LONG z;

    action = act;
    for (k = 0; k < moments; k++) {
        note_windows();
        started = done = 0;
        con = Open((STRPTR)spec, MODE_NEWFILE);
        if (!con) {
            probe_s("no console\n");
            return;
        }
        Write(con, (APTR)"x\n", 2);
        port = ((struct FileHandle *)BADDR(con))->fh_Type;
        if (act)
            Close(con);
        if (!CreateNewProcTags(NP_Entry, (ULONG)waiter, NP_Priority, pri, NP_StackSize, 8192, NP_ConsoleTask, 0,
                               TAG_DONE)) {
            probe_s("no process\n");
            return;
        }
        Delay(2);
        for (z = 0; z < k * 4000; z++)
            ;
        close_window();
        for (i = 0; i < 25 && !done; i++)
            Delay(1);
        waits += !done;
        for (i = 0; i < 200 && !done; i++)
            Delay(1);
        if (!act)
            Close(con);
        Delay(2);
        left += new_window() != NULL;
        close_window();
    }
    probe_s(spec + 19);
    probe_ch(' ');
    probe_s(what);
    probe_s(" at ");
    probe_dec(pri);
    probe_s(": waits on ");
    probe_dec(waits);
    probe_s(", window left ");
    probe_dec(left);
    probe_ch('\n');
}

int main(void)
{
    static const BYTE pris[] = { 0, 5, 6 };
    WORD p;

    if (!open_intuition())
        return 20;
    SetTaskPri(FindTask(NULL), 0);
    P_SECTION("the window goes while somebody waits");
    for (p = 0; p < 3; p++) {
        sweep("CON:10/20/300/100/T/AUTO/CLOSE", "WaitForChar()", 0, pris[p], 6);
        sweep("CON:10/20/300/100/T/WAIT/CLOSE", "ACTION_WAIT_CHAR", ACTION_WAIT_CHAR, pris[p], 1);
        sweep("CON:10/20/300/100/T/WAIT/CLOSE", "ACTION_READ", ACTION_READ, pris[p], 1);
        sweep("CON:10/20/300/100/T/AUTO/WAIT/CLOSE", "ACTION_WAIT_CHAR", ACTION_WAIT_CHAR, pris[p], 1);
    }
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
