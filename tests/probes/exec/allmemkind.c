/*
 * Probe (Phase 292): all chip memory is taken, then all fast memory (see allmem.h).
 */
#include "allmem.h"

static void rounds(struct Window *w, struct Window *over)
{
    take_round("chip memory", 8, MEMF_CHIP, w, over);
    take_round("fast memory", 8, MEMF_FAST, w, over);
}

int main(void)
{
    return allmem(rounds);
}
