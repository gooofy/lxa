/*
 * Probe: more of what programs call while the user drags a window (dragcalls.h).
 */
#include "dragcalls.h"

static void all(void)
{
#define ONE(c) one(#c, c, FALSE)
    ONE(c_move);
    ONE(c_size);
    ONE(c_moveb);
    ONE(c_box);
    ONE(c_tofront);
    ONE(c_aback);
    ONE(c_zip);
    ONE(c_activate);
    ONE(c_titles);
    ONE(c_titlesthere);
    ONE(c_showtitle);
    ONE(c_text);
    ONE(c_textthere);
    ONE(c_screentext);
}
