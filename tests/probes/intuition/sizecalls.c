/*
 * Probe: what programs call while the user sizes a window (dragcalls.h).
 */
#include "dragcalls.h"

static void all(void)
{
#define ONE(c) one(#c, c, TRUE)
    ONE(c_nothing);
    ONE(c_front);
    ONE(c_movethis);
    ONE(c_openactive);
    ONE(c_close);
    ONE(c_move);
    ONE(c_size);
    ONE(c_box);
    ONE(c_zip);
    ONE(c_activate);
    ONE(c_text);
    ONE(c_limits);
    ONE(c_limitsback);
    ONE(c_closea);
}
