/*
 * Probe: what programs call while the user drags a window (dragcalls.h).
 */
#include "dragcalls.h"

static void all(void)
{
#define ONE(c) one(#c, c, FALSE)
    ONE(c_nothing);
    ONE(c_front);
    ONE(c_back);
    ONE(c_wbfront);
    ONE(c_depth);
    ONE(c_movescreen);
    ONE(c_movethis);
    ONE(c_beep);
    ONE(c_openscreen);
    ONE(c_closescreen);
    ONE(c_open);
    ONE(c_close);
    ONE(c_openthere);
    ONE(c_close);
    ONE(c_openactive);
    ONE(c_close);
}
