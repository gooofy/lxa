/*
 * Probe: the same as filtercode with GT_GetIMsg() and GT_ReplyIMsg().
 * How to read a line: filtercode.h.
 */
#include "filtercode.h"

int main(void)
{
    if (!filter_init(2))
        return 20;
    sliders();
    listviews();
    others();
    return filter_exit();
}
