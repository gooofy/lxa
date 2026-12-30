/* Probe (Task S23): the user ends the input of a WAIT or AUTO console while nobody
 * reads and handles are still open.  The program has priority 0, below that of
 * the process that closes the window: nothing may keep it from running. */
#include "consteps.h"

int main(void)
{
    if (!open_intuition())
        return 20;
    SetTaskPri(FindTask(NULL), 0);
    one_case("CON:10/20/300/100/again/WAIT/CLOSE", "wx*cwrx");
    one_case("CON:10/20/300/100/again/WAIT/CLOSE", "wx*bwx");
    one_case("CON:10/20/300/100/again/WAIT/CLOSE", "wx*ccbwx");
    one_case("CON:10/20/300/100/two/WAIT/CLOSE", "w*cwxwx");
    one_case("CON:10/20/300/100/auto/AUTO/CLOSE", "wcwbwx");
    one_case("CON:10/20/300/100/both/AUTO/WAIT/CLOSE", "wcwx*bwx");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
