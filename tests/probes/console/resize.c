/*
 * Probe (Phase 281): a window with an idle console, cursor on, is made smaller
 * and larger: where the cursor goes, when, and that the borders stay intact.
 * rdd: original look (prints hashes of the window's borders)
 * rdd: the look is in borders=0x[0-9a-f]+
 */
#include "conresize.h"

static void both(ULONG gzz)
{
    run(gzz ? "GimmeZeroZero, narrower, cursor cut off" : "narrower, cursor cut off",
        gzz, "HHH\2333;9H", -40, 0);
    run(gzz ? "GimmeZeroZero, lower, cursor cut off" : "lower, cursor cut off",
        gzz, "HHH\n\n\n\nHHH\2336;3H", 0, -24);
    run(gzz ? "GimmeZeroZero, smaller, cursor cut off" : "smaller, cursor cut off",
        gzz, "HHHHHHHHH\nEE\2336;12H", -40, -24);
    run(gzz ? "GimmeZeroZero, smaller, cursor kept" : "smaller, cursor kept",
        gzz, "HHH\nHH\2332;2H", -40, -24);
    run(gzz ? "GimmeZeroZero, larger" : "larger",
        gzz, "HHH\nHH\2332;2H", 40, 24);
}

int main(void)
{
    struct Window *back;

    if (!cm_init())
        return 20;
    back = behind();
    if (!back)
        return 20;
    both(FALSE);
    both(TRUE);
    CloseWindow(back);
    cm_exit();
    return 0;
}
