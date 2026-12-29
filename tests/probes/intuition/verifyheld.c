/*
 * Which calls wait while a question of intuition is not answered, and what becomes of
 * it: the time ends it, not the call.
 * With a button held.
 */
#include "verifyone.h"

int main(void)
{
    if (!begin())
        return 20;
    one("OpenWindow", 1, c_open, TRUE);
    one("Request, same window", 1, c_ask_a, TRUE);
    one("OpenWindow", 2, c_open, TRUE);
    one("CloseWindow", 2, c_close, TRUE);
    one("Request", 2, c_ask_b, TRUE);
    one("OpenWindow", 3, c_open, FALSE);
    one("EndRequest", 3, c_end_b, FALSE);
    one("OpenWindow", 4, c_open, TRUE);
    one("CloseWindow", 4, c_close, TRUE);
    one("Request", 4, c_ask_b, TRUE);
    cleanup();
    return 0;
}
