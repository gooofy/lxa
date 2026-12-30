/*
 * Probe (Task S23): a CON: window with WAIT stays after the last Close().  What
 * closes it, what if the user has ended its input before, what about another
 * handle, raw mode, AUTO, and ten of them at once?
 */
#include "consteps.h"

static void many(void)
{
    BPTR h[10];
    struct Window *w;
    int i, n = 0;

    P_SECTION("ten windows");
    note_windows();
    for (i = 0; i < 10; i++)
        h[i] = Open((STRPTR)"CON:10/20/300/100/many/WAIT/CLOSE", MODE_NEWFILE);
    for (i = 0; i < 10; i++)
        if (h[i])
            Close(h[i]);
    Delay(5);
    for (; (w = new_window()) != NULL && n < 20; n++)
        click_close(w);
    P_LONG("closed", n);
}

int main(void)
{
    if (!open_intuition())
        return 20;
    one_case("CON:10/20/300/100/keys/WAIT/CLOSE", "wxndzb");
    one_case("CON:10/20/300/100/gadget/WAIT/CLOSE", "wxc");
    one_case("CON:10/20/300/100/before/WAIT/CLOSE", "wcx");
    one_case("CON:10/20/300/100/read/WAIT/CLOSE", "wrb=anr");
    one_case("CON:10/20/300/100/raw/WAIT/CLOSE", "wmx");
    one_case("RAW:10/20/300/100/cooked/WAIT/CLOSE", "wMx");
    one_case("CON:10/20/300/100/two handles/WAIT", "w*xwx");
    one_case("CON:10/20/300/100/again/WAIT", "wxan*rwx");
    one_case("CON:10/20/300/100/unused/WAIT/AUTO", "");
    one_case("CON:10/20/300/100/auto/WAIT/AUTO", "wcwx");
    one_case("CON:10/20/300/100/auto closed/WAIT/AUTO", "wcx");
    many();
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
