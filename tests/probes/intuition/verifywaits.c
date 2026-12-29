/*
 * Which calls wait while a question of intuition is not answered, and what becomes of
 * it: the time ends it, not the call.
 */
#include "verifyone.h"

int main(void)
{
    if (!begin())
        return 20;
    one("OpenWindow", 0, c_open, TRUE);
    one("CloseWindow", 0, c_close, TRUE);
    one("Request", 0, c_ask_b, TRUE);
    one("EndRequest", 0, c_end_b, TRUE);
    one("Request, same window", 0, c_ask_a, TRUE);
    one("MoveWindow", 0, c_move, FALSE);
    one("ChangeWindowBox", 0, c_box, FALSE);
    one("MoveWindowInFrontOf", 0, c_infront, FALSE);
    one("SetWindowTitles", 0, c_titles, FALSE);
    one("OpenScreen", 0, c_oscreen, FALSE);
    one("CloseScreen", 0, c_cscreen, FALSE);
    cleanup();
    return 0;
}
