/*
 * Probe: the same as filtercode, but the program changes all fields of the message
 * between the two calls.
 * How to read a line: filtercode.h.
 */
#include "filtercode.h"

int main(void)
{
    if (!filter_init(1))
        return 20;
    sliders();
    listviews();
    others();
    return filter_exit();
}
