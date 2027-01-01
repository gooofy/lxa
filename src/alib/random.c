/*
 * random.c - FastRand(), RangeRand()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/types.h>

#include <clib/alib_protos.h>

ULONG RangeSeed;        /* a program may set it */

/* The documentation has the exclusive or always: then every seed ends at the same
 * number after 32 steps.  amiga.lib does it when a 1 is shifted out, and for 0. */
ULONG FastRand(ULONG seed)
{
    return (LONG)seed > 0 ? seed << 1 : (seed << 1) ^ 0x1d872b41;
}

/* 0 to max - 1, and 0 to 65535 for 0; only the lower 16 bits of `max` count.  One
 * step for each bit of the largest number, as amiga.lib does it: the same
 * RangeSeed gives the same numbers. */
UWORD RangeRand(ULONG max)
{
    UWORD range = max, left = range - 1;
    ULONG seed = RangeSeed;

    do
        seed = FastRand(seed);
    while (left >>= 1);
    RangeSeed = seed;
    return range ? (UWORD)(((ULONG)(UWORD)seed * range) >> 16) : (UWORD)seed;
}
