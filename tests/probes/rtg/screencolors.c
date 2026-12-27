/*
 * Probe: SA_Colors and SA_Colors32 of a screen in an RTG mode (see
 * tests/probes/intuition/screencolors.c).
 *
 * rdd: profile rtg
 */
#define SCREEN_ID 0x50041000        /* UAE 800x600, 8 bit */
#define SCREEN_DEPTH 8
#include "../intuition/screencolors.c"
