/*
 * Probe (Phase 281): results and condition codes of mathffp.library's
 * arithmetic at the ends of the number range.  KickPascal's programs branch
 * on V after every operation ("Overflow error."); its 3D demo multiplies
 * numbers that get smaller and smaller.  One line per pair of operands: D0
 * and the CCR bits N Z V (X and C are left out, they carry nothing).
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

/* ULONG mcall(base, lvo, d0, d1, ccr*) */
ULONG mcall(struct Library *base, LONG lvo, ULONG d0, ULONG d1, ULONG *ccr);
__asm__(
    "    .text\n"
    "    .globl _mcall\n"
    "_mcall:\n"
    "    movem.l d2-d7/a2-a6,-(sp)\n"
    "    move.l 48(sp),a6\n"
    "    move.l 48(sp),a2\n"
    "    add.l 52(sp),a2\n"
    "    movem.l 56(sp),d0-d1\n"
    "    move.w #0,ccr\n"
    "    jsr (a2)\n"
    "    .short 0x42c7\n"              /* move.w ccr,d7 */
    "    move.l 64(sp),a0\n"
    "    and.l #0x1f,d7\n"
    "    move.l d7,(a0)\n"
    "    movem.l (sp)+,d2-d7/a2-a6\n"
    "    rts\n");

/* mantissa in the upper 24 bits, exponent (excess 64) in the lower 7 */
static const ULONG mant[] = { 0x80000000UL, 0xc0000000UL, 0xffffff00UL };
static const UBYTE expo[] = { 0x01, 0x02, 0x03, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x3f, 0x40, 0x41, 0x42,
                              0x5d, 0x5e, 0x5f, 0x60, 0x61, 0x62, 0x7d, 0x7e, 0x7f };
#define N(a) ((WORD)(sizeof(a) / sizeof((a)[0])))

static void show(const char *name, struct Library *ffp, LONG lvo, ULONG a, ULONG b)
{
    ULONG ccr = 0, r = mcall(ffp, lvo, a, b, &ccr);

    probe_s(name);
    probe_ch(' ');
    probe_hex(a, 8);
    probe_ch(' ');
    probe_hex(b, 8);
    probe_s(": ");
    probe_hex(r, 8);
    probe_ch(' ');
    probe_ch(ccr & 0x08 ? 'N' : '-');
    probe_ch(ccr & 0x04 ? 'Z' : '-');
    probe_ch(ccr & 0x02 ? 'V' : '-');
    probe_ch('\n');
}

/* close to an end of the range, or as far outside as possible */
static BOOL at_end(WORD e)
{
    return (e >= -2 && e <= 2) || (e >= 126 && e <= 129) || e < -60 || e > 188;
}

static ULONG rnd_state = 0x1234567UL;

static ULONG rnd(void)
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 17;
    rnd_state ^= rnd_state << 5;
    return rnd_state;
}

int main(void)
{
    struct Library *ffp = OpenLibrary((CONST_STRPTR)"mathffp.library", 0);
    WORD i, j, m;

    if (!ffp)
        return 20;
    P_SECTION("SPMul, SPDiv: exponents around both ends");
    for (i = 0; i < N(expo); i++)
        for (j = 0; j < N(expo); j++) {
            WORD mul = expo[i] + expo[j] - 64, div = expo[i] - expo[j] + 64;

            for (m = 0; m < 9; m++) {
                ULONG a = mant[m / 3] | expo[i] | ((i ^ m) & 1 ? 0x80 : 0), b = mant[m % 3] | expo[j];

                if (at_end(mul))
                    show("mul", ffp, -78, a, b);
                if (at_end(div))
                    show("div", ffp, -84, a, b);
            }
        }
    P_SECTION("SPMul, SPDiv: second number negative");
    for (i = 0; i < N(expo); i++)
        for (j = 0; j < N(expo); j++) {
            WORD mul = expo[i] + expo[j] - 64, div = expo[i] - expo[j] + 64;

            for (m = 0; m < 6; m++) {
                static const UBYTE pair[3][2] = { { 0, 0 }, { 0, 2 }, { 2, 0 } };
                ULONG a = mant[pair[m / 2][0]] | expo[i] | (m & 1 ? 0x80 : 0);
                ULONG b = mant[pair[m / 2][1]] | expo[j] | 0x80;

                if ((mul >= -1 && mul <= 1) || (mul >= 127 && mul <= 128))
                    show("mul", ffp, -78, a, b);
                if ((div >= -1 && div <= 1) || (div >= 126 && div <= 128))
                    show("div", ffp, -84, a, b);
            }
        }
    P_SECTION("SPAdd, SPSub: at the largest and the smallest numbers");
    for (i = 0; i < 9; i++)
        for (j = 0; j < 4; j++) {
            static const UBYTE pair[4][2] = { { 0x7f, 0x7f }, { 0x7f, 0x7e }, { 0x01, 0x01 }, { 0x02, 0x01 } };
            ULONG a = mant[i / 3] | pair[j][0], b = mant[i % 3] | pair[j][1];

            show("add", ffp, -66, a, b);
            show("add", ffp, -66, a | 0x80, b | 0x80);
            show("add", ffp, -66, a, b | 0x80);
            show("sub", ffp, -72, a, b);
            show("sub", ffp, -72, a | 0x80, b);
            show("sub", ffp, -72, b, a);
        }
    P_SECTION("ordinary numbers");
    for (i = 0; i < 100; i++) {
        ULONG a = (rnd() & 0xffffff80UL) | 0x80000000UL | (0x38 + (rnd() >> 28));
        ULONG b = (rnd() & 0xffffff80UL) | 0x80000000UL | (0x38 + (rnd() >> 28));

        show("mul", ffp, -78, a, b);
        show("div", ffp, -84, a, b);
        show("add", ffp, -66, a, b);
        show("sub", ffp, -72, a, b);
    }
    P_SECTION("zero");
    show("mul", ffp, -78, 0, 0xc0000041UL);
    show("mul", ffp, -78, 0xc00000c1UL, 0);
    show("div", ffp, -84, 0, 0xc0000041UL);
    show("add", ffp, -66, 0, 0xc00000c1UL);
    show("add", ffp, -66, 0xc00000c1UL, 0);
    show("add", ffp, -66, 0xc0000041UL, 0xc00000c1UL);
    show("sub", ffp, -72, 0xc0000041UL, 0xc0000041UL);
    show("sub", ffp, -72, 0, 0xc0000041UL);
    CloseLibrary(ffp);
    return 0;
}
