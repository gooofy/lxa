/*
 * Probe (Phase 281): sizecovered.c with a super bitmap window.  It is a
 * GimmeZeroZero one: 3.1 hangs when another one is sized and uncovered.
 * rdd: original look (prints hashes of the screen)
 * rdd: the look is in 0x[0-9a-f]{8}
 */
#define TYPE "super gzz", WA_SuperBitMap, TRUE
#include "sizecovered.c"
