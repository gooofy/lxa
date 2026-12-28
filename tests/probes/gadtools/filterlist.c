/*
 * Probe: the same as filtercode, for listviews, for messages that the program does
 * not get, and for the other kinds.
 * How to read a line: filtercode.h.
 */
#include "filtercode.h"

int main(void)
{
    if (!filter_init(0))
        return 20;
    listviews();
    kept();
    others();
    return filter_exit();
}
