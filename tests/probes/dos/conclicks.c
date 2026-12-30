/* Probe (Task S23): a program writes short texts to its AUTO window and asks for
 * a key in between, and the user clicks the close gadget meanwhile, each time
 * at another moment.  All at priority 0. */
#include "conopen.h"

#define ROUNDS 12

static BPTR con;
static volatile LONG clicked, done;

static void writer(void)
{
    LONG i, after = 0;

    for (i = 0; after < 40; i++) {      /* it is at it when the click comes */
        Write(con, (APTR)".", 1);
        if (i % 40 == 39)
            Write(con, (APTR)"\n", 1);
        WaitForChar(con, 0);
        if (clicked)
            after++;
    }
    Forbid();
    done = 1;
}

int main(void)
{
    LONG round, i, ended = 0;
    volatile LONG busy;

    if (!open_intuition())
        return 20;
    SetTaskPri(FindTask(NULL), 0);
    for (round = 0; round < ROUNDS; round++) {
        note_windows();
        con = Open((STRPTR)"CON:10/20/400/100/clicks/AUTO/CLOSE", MODE_NEWFILE);
        if (!con)
            break;
        clicked = done = 0;
        CreateNewProcTags(NP_Entry, (ULONG)writer, NP_Name, (ULONG)"writer", NP_Priority, 0,
                          NP_StackSize, 8192, TAG_DONE);
        Delay(6 + round % 5);
        for (busy = round * 1100; busy; busy--)
            ;
        if (new_window())
            click_close(new_window());
        clicked = 1;
        for (i = 0; i < 200 && !done; i++)
            Delay(2);
        if (!done)
            break;              /* the console is in use for ever */
        ended++;
        if (new_window())
            click_close(new_window());
        Close(con);
        Delay(5);
    }
    P_LONG("rounds that ended", ended);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
