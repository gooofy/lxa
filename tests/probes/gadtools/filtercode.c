/*
 * Probe: what GT_FilterIMsg() and GT_PostFilterIMsg() write into Intuition's message
 * of a slider or scroller.
 * How to read a line: filtercode.h.
 */
#include "filtercode.h"

int main(void)
{
    if (!filter_init(0))
        return 20;
    sliders();
    slider_classes();
    return filter_exit();
}
