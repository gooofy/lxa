/* Probe (Task S23): several processes write to one console, wait for a key and
 * read, while the user ends its input again and again: all of them come to
 * their end, no window stays and no memory is lost.  All at low priorities. */
#include "conopen.h"
#include <exec/memory.h>

static BPTR con;
static volatile LONG left;
static volatile BOOL stop;
static volatile LONG bad;

static void writer(void)
{
    static const char text[] = "some output of a writer\n";
    LONG i;

    for (i = 0; i < 40 && !stop; i++) {
        if (Write(con, (APTR)text, sizeof(text) - 1) != sizeof(text) - 1)
            bad++;
        if (i % 7 == 0)
            Delay(1);
    }
    Forbid();
    left--;
}

static void asker(void)
{
    LONG i;

    for (i = 0; i < 20 && !stop; i++)
        WaitForChar(con, 40000);
    Forbid();
    left--;
}

static void reader(void)
{
    char buf[80];
    LONG i;

    for (i = 0; i < 4; i++)
        Read(con, buf, sizeof(buf));
    Forbid();
    left--;
}

static void start(void (*what)(void), LONG pri)
{
    Forbid();
    if (CreateNewProcTags(NP_Entry, (ULONG)what, NP_Name, (ULONG)"many", NP_Priority, pri,
                          NP_StackSize, 8192, TAG_DONE))
        left++;
    Permit();
}

/* the user ends the input, with the gadget or Ctrl-\ */
static void end_input(BOOL gadget)
{
    struct Window *w = new_window();

    if (!w)
        return;
    if (gadget) {
        click_close(w);
        return;
    }
    ActivateWindow(w);
    Delay(1);
    key(KEY_BACKSLASH, IEQUALIFIER_CONTROL);
}

static void one_round(const char *spec, BOOL reads)
{
    LONG i;

    P_SECTION(spec);
    note_windows();
    con = Open((STRPTR)spec, MODE_NEWFILE);
    if (!con)
        return;
    stop = FALSE;
    left = 0;
    start(writer, 0);
    start(writer, 1);
    start(asker, 0);
    if (reads)
        start(reader, 0);
    for (i = 0; left && i < 400; i++) {
        if (i % 5 == 2)
            end_input(!reads);
        else
            Delay(1);
    }
    P_LONG("left", left);
    stop = TRUE;
    for (i = 0; left && i < 100; i++) {
        end_input(FALSE);
        Delay(2);
    }
    if (left)
        return;                 /* still in use: nothing can be closed */
    Close(con);
    Delay(3);
    for (i = 0; i < 5 && new_window(); i++) {
        end_input(FALSE);
        Delay(3);
    }
    P_BOOL("a window stays", new_window() != NULL);
}

int main(void)
{
    ULONG before = 0;
    LONG i;

    if (!open_intuition())
        return 20;
    SetTaskPri(FindTask(NULL), 0);
    for (i = 0; i < 2; i++) {
        if (i == 1) {           /* the first round loads what stays */
            Delay(20);
            before = AvailMem(MEMF_ANY);
        }
        one_round("CON:10/20/300/100/T/AUTO/CLOSE", FALSE);
        one_round("CON:10/20/300/100/T/AUTO/CLOSE/WAIT", FALSE);
        one_round("CON:10/20/300/100/T/AUTO/CLOSE/WAIT", TRUE);
        one_round("CON:10/20/300/100/T/CLOSE/WAIT", TRUE);
    }
    Delay(20);
    P_BOOL("memory lost", (LONG)(before - AvailMem(MEMF_ANY)) > 2000);
    P_BOOL("a Write() failed", bad != 0);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
