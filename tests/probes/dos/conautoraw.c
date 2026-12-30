/*
 * Probe (Task S23): AUTO and the close gadget with raw mode, from the beginning
 * (RAW:, or SetMode() before the window is there) or later.
 */
#include "consteps.h"

int main(void)
{
    if (!open_intuition())
        return 20;
    one_case("RAW:10/20/300/100/raw/AUTO", "wc?b?");
    one_case("RAW:10/20/300/100/read/AUTO", "rca=");
    one_case("RAW:10/20/300/100/cooked/AUTO", "wMc");
    one_case("CON:10/20/300/100/before/AUTO", "mwc?Mc");
    one_case("CON:10/20/300/100/back/AUTO", "mMwc");
    one_case("CON:10/20/300/100/later/AUTO", "wmMc");
    one_case("CON:10/20/300/100/report/CLOSE", "wmc?");
    one_case("RAW:10/20/300/100/no report/CLOSE", "wc?");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
