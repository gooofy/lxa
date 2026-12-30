/*
 * Probe (Phase 292): all memory is taken, in blocks of 16 bytes and more (see allmem.h).
 */
#include "allmem.h"

static void rounds(struct Window *w, struct Window *over)
{
    take_round("all of it, blocks of 16 bytes and more", 16, MEMF_ANY, w, over);
}

int main(void)
{
    return allmem(rounds);
}
