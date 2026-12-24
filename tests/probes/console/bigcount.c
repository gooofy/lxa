/*
 * Probe (Phase 281): moving up and down, line and scroll commands with counts
 * up to 32767 in a full-size window: the screen, the cursor, and that a large
 * count is not carried out one by one.
 */
#include "bigcount.h"

int main(void)
{
    LONG v[10];

    if (!big_open())
        return 20;
    v[0] = 0; v[1] = 1; v[2] = rows - 1; v[3] = rows; v[4] = rows + 1;
    v[5] = 2 * rows; v[6] = 999; v[7] = 9999; v[8] = 32767; v[9] = -1;
    counts("up from the middle", 'A', rows / 2, 7, v);
    counts("down from the middle", 'B', rows / 2, 7, v);
    counts("next line from the middle", 'E', rows / 2, 7, v);
    counts("previous line from the middle", 'F', rows / 2, 7, v);
    counts("insert line in row 5", 'L', 4, 7, v);
    counts("delete line in row 5", 'M', 4, 7, v);
    counts("scroll up", 'S', 4, 7, v);
    counts("scroll down", 'T', 4, 7, v);
    big_close();
    return 0;
}
