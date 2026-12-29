/*
 * Probe: more of what programs call while the user drags a window (dragcalls.h).
 */
#include "dragcalls.h"

static void all(void)
{
#define ONE(c) one(#c, c, FALSE)
    ONE(c_idcmp);
    ONE(c_limits);
    ONE(c_limitsback);
    ONE(c_refresh);
    ONE(c_frame);
    ONE(c_pointer);
    ONE(c_menus);
    ONE(c_nomenus);
    ONE(c_request);
    ONE(c_endrequest);
    ONE(c_ibase);
    ONE(c_pub);
    ONE(c_closea);
}
