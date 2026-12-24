/*
 * Probe (Phase 281): where the cursor of an idle console unit goes when the
 * window is made smaller, for each way its cell can be cut off, and what
 * happens to the text.
 */
#define RESIZE_NO_BORDERS
#include "conresize.h"

int main(void)
{
    if (!cm_init())
        return 20;
    run("narrower, cursor in the last row", FALSE, "\2336;9H", -40, 0);
    run("narrower, cursor in the new last column", FALSE, "\2332;7H", -40, 0);
    run("narrower, cursor in the first cut column", FALSE, "\2332;8H", -40, 0);
    run("narrower, wrap pending", FALSE, "\2332;1HHHHHHHHHHHHH", -40, 0);
    run("lower, every row filled", FALSE, "H\nHH\nHHH\nHHHH\nHHHHH\nHHHHHH", 0, -24);
    run("lower by one, every row filled", FALSE, "H\nHH\nHHH\nHHHH\nHHHHH\nHHHHHH", 0, -8);
    run("lower, cursor in the new last row", FALSE, "\2333;2H", 0, -24);
    run("lower, cursor one below", FALSE, "H\nHH\nHHH\nHHHH\nHHHHH\2334;2H", 0, -24);
    run("cursor off, smaller", FALSE, "\2330 pH\nHH\nHHH\nHHHH\nHHHHH\nHHHHHHHHH", -40, -24);
    run("smaller, column cut off", FALSE, "HHH\nHH\2332;9H", -40, -24);
    run("smaller, both, new last row", FALSE, "HHH\nHH\2333;9H", -40, -24);
    cm_exit();
    return 0;
}
