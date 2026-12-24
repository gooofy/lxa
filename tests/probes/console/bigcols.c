/*
 * Probe (Phase 281): moving left and right, inserting and deleting characters
 * with counts up to 32767 in a full-size window (see bigcount).
 */
#include "bigcount.h"

int main(void)
{
    LONG h[14];

    if (!big_open())
        return 20;
    h[0] = 0; h[1] = 1; h[2] = cols - 8; h[3] = cols - 7; h[4] = cols; h[5] = cols + 1;
    h[6] = 999; h[7] = cols * rows; h[8] = 9999; h[9] = 32767; h[10] = -1;
    counts("forward from the middle", 'C', rows / 2, 7, h);
    counts("backward from the middle", 'D', rows / 2, 7, h);
    counts("insert character", '@', 4, 1, h);
    counts("delete character", 'P', 4, 1, h);
    big_close();
    return 0;
}
