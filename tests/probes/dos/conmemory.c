/* Probe (Task S23): what a console leaves in memory, for each way in which its
 * window can close: by the user before or after the last Close(), by Close(),
 * or because nothing was ever written.  At priority 0. */
#include "conopen.h"
#include <exec/memory.h>


/* steps: w a text, c the close gadget, * another handle, x Close() */
static void one_console(const char *spec, const char *steps)
{
    BPTR con[2] = {0, 0};
    struct MsgPort *old;
    int n = 1;

    note_windows();
    con[0] = Open((STRPTR)spec, MODE_NEWFILE);
    if (!con[0])
        return;
    old = SetConsoleTask(((struct FileHandle *)BADDR(con[0]))->fh_Type);
    for (; *steps; steps++) {
        struct Window *w = new_window();

        if (*steps == 'w')
            Write(con[n - 1], (APTR)"output\n", 7);
        else if (*steps == 'c' && w)
            click_close(w);
        else if (*steps == '*')
            con[n++] = Open((STRPTR)"*", MODE_OLDFILE);
        else if (*steps == 'x') {
            Close(con[--n]);
            Delay(1);
        }
    }
    SetConsoleTask(old);
    if (new_window())
        probe_s("  a window is left\n");
}

static void memory(const char *spec, const char *steps)
{
    ULONG before;

    one_console(spec, steps);       /* loads what stays */
    Delay(3);
    before = AvailMem(MEMF_ANY);
    one_console(spec, steps);
    Delay(3);
    probe_s(steps);
    P_LONG(": bytes lost", (LONG)(before - AvailMem(MEMF_ANY)));
}

int main(void)
{
    /* a name, then its cases */
    static const char *const cases[][7] = {
        {"CON:10/20/300/100/T/CLOSE", "wcx"},
        {"CON:10/20/300/100/T/WAIT/CLOSE", "wxc", "wcx", "wx*cx"},
        {"CON:10/20/300/100/T/AUTO/CLOSE", "wx", "wcx", "wcwx", "x"},
        {"CON:10/20/300/100/T/AUTO/WAIT/CLOSE", "wxc", "wcx", "wcwxc", "wx*cx", "w*xxc", "x"}};
    int i, j;

    if (!open_intuition())
        return 20;
    SetTaskPri(FindTask(NULL), 0);
    for (i = 0; i < 4; i++) {
        P_SECTION(cases[i][0]);
        for (j = 1; j < 7 && cases[i][j]; j++)
            memory(cases[i][0], cases[i][j]);
    }
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
