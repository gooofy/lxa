/*
 * Probe: mathieeesingtrans.library.  Every function over a grid of numbers,
 * among them the ends of the range, infinity, NaN and values outside of the
 * function's domain: the bits of the result, one line per function and
 * number.  (Directory Opus 5's diskinfo.module needs the library.)
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

/* ULONG mcall(base, lvo, d0, d1, a0): D0; D2-D7/A2-A6 must survive */
ULONG mcall(struct Library *base, LONG lvo, ULONG d0, ULONG d1, ULONG *a0);
extern ULONG mcall_kept;
__asm__(
    "    .text\n"
    "    .globl _mcall\n"
    "_mcall:\n"
    "    movem.l d2-d7/a2-a6,-(sp)\n"
    "    move.l 48(sp),a6\n"
    "    move.l a6,a2\n"
    "    add.l 52(sp),a2\n"
    "    movem.l 56(sp),d0-d1\n"
    "    move.l 64(sp),a0\n"
    "    move.l #0x12345678,d2\n"
    "    move.l d2,d3\n"
    "    move.l d2,d4\n"
    "    jsr (a2)\n"
    "    eor.l d2,d3\n"
    "    eor.l d2,d4\n"
    "    or.l d4,d3\n"
    "    eor.l #0x12345678,d2\n"
    "    or.l d3,d2\n"
    "    or.l d2,_mcall_kept\n"
    "    movem.l (sp)+,d2-d7/a2-a6\n"
    "    rts\n"
    "    .data\n"
    "    .even\n"
    "    .globl _mcall_kept\n"
    "_mcall_kept: .long 0\n"
    "    .text\n");

#define N(a) ((WORD)(sizeof(a) / sizeof((a)[0])))

static const ULONG num[] = {
    0x00000000UL, 0x80000000UL,                 /* 0, -0 */
    0x3f800000UL, 0xbf800000UL,                 /* 1, -1 */
    0x3f000000UL, 0xbf000000UL,                 /* 0.5, -0.5 */
    0x3e99999aUL, 0x40000000UL, 0xc0000000UL,   /* 0.3, 2, -2 */
    0x3fc90fdbUL, 0x40490fdbUL, 0x40c90fdbUL,   /* pi/2, pi, 2 pi */
    0x402df854UL, 0x41200000UL, 0x42c80000UL,   /* e, 10, 100 */
    0x3a83126fUL, 0x358637bdUL,                 /* 0.001, 1e-6 */
    0x42b17217UL, 0x42b17218UL, 0xc2aeac50UL,   /* about where exp() leaves the range */
    0x49742400UL, 0x4e6e6b28UL,                 /* 1e6, 1e9 */
    0x7f7fffffUL, 0x00800000UL, 0x00000001UL,   /* largest, smallest, smallest denormal */
    0x7f800000UL, 0xff800000UL, 0x7fc00000UL    /* +-infinity, NaN */
};

/* for Pow.  3.1 never returns from Pow when the exponent is a whole number
 * other than 0 and 1 (unless the number is 0), so those are left out. */
static const ULONG expo[] = {
    0x00000000UL, 0x80000000UL, 0x3f800000UL,   /* 0, -0, 1 */
    0x3f000000UL, 0xbf000000UL, 0x3e99999aUL,   /* 0.5, -0.5, 0.3 */
    0x40200000UL, 0xc0200000UL, 0x40490fdbUL,   /* 2.5, -2.5, pi */
    0x358637bdUL, 0x42c88000UL,                 /* 1e-6, 100.25 */
    0x00000001UL,                               /* smallest denormal */
    0x7f800000UL, 0xff800000UL, 0x7fc00000UL    /* +-infinity, NaN */
};

static const ULONG whole[] = { 0x40000000UL, 0x40400000UL, 0xbf800000UL, 0xc0000000UL, 0x4e6e6b28UL };

static const struct { const char *name; WORD lvo; } fn[] = {
    { "Atan", -30 }, { "Sin", -36 }, { "Cos", -42 }, { "Tan", -48 }, { "Sinh", -60 }, { "Cosh", -66 },
    { "Tanh", -72 }, { "Exp", -78 }, { "Log", -84 }, { "Sqrt", -96 }, { "Tieee", -102 }, { "Fieee", -108 },
    { "Asin", -114 }, { "Acos", -120 }, { "Log10", -126 }
};

int main(void)
{
    struct Library *lib = OpenLibrary((CONST_STRPTR)"mathieeesingtrans.library", 0);
    WORD i, j;

    probe_s("open = ");
    probe_s(lib ? "yes" : "no");
    probe_ch('\n');
    if (!lib)
        return 20;
    P_LONG("version", lib->lib_Version);
    P_LONG("revision", lib->lib_Revision);
    P_LONG("open count", lib->lib_OpenCnt);
    P_LONG("vectors", lib->lib_NegSize / 6);
    for (i = 0; i < N(fn); i++) {
        P_SECTION(fn[i].name);
        for (j = 0; j < N(num); j++) {
            ULONG r;

            /* 3.1's answer depends on what was computed before: 1 or the number */
            if (fn[i].lvo == -42 && num[j] - 1 < 0x00800000UL)
                continue;
            r = mcall(lib, fn[i].lvo, num[j], 0, NULL);
            probe_hex(num[j], 8);
            probe_s(" = ");
            probe_hex(r, 8);
            probe_ch('\n');
        }
    }
    P_SECTION("Sincos: sine, cosine");
    for (j = 0; j < N(num); j++) {
        ULONG c[3] = { 0x11111111UL, 0x22222222UL, 0x33333333UL };
        ULONG r = mcall(lib, -54, num[j], 0, &c[1]);

        probe_hex(num[j], 8);
        probe_s(" = ");
        probe_hex(r, 8);
        probe_ch(' ');
        probe_hex(c[1], 8);
        probe_s(c[0] == 0x11111111UL && c[2] == 0x33333333UL ? "\n" : " wrote too much\n");
    }
    P_SECTION("Cos of powers of two");
    for (i = 0; i < 27; i++) {
        ULONG a = (ULONG)(i ? i * 4 : 1) << 23;

        probe_hex(a, 8);
        probe_s(" = ");
        probe_hex(mcall(lib, -42, a, 0, NULL), 8);
        probe_ch('\n');
    }
    P_SECTION("Pow: 0 with a whole exponent");
    for (i = 0; i < 2; i++)
        for (j = 0; j < N(whole); j++) {
            probe_hex(num[i], 8);
            probe_ch(' ');
            probe_hex(whole[j], 8);
            probe_s(" = ");
            probe_hex(mcall(lib, -90, num[i], whole[j], NULL), 8);
            probe_ch('\n');
        }
    P_SECTION("Pow: number, exponent");
    for (i = 0; i < N(num); i++)
        for (j = 0; j < N(expo); j++) {
            ULONG r;

            if (num[i] > 0x80000000UL && (expo[j] & 0x7f800000UL) == 0x7f800000UL)
                continue;       /* nor for a negative number and infinity or NaN */
            r = mcall(lib, -90, num[i], expo[j], NULL);

            probe_hex(num[i], 8);
            probe_ch(' ');
            probe_hex(expo[j], 8);
            probe_s(" = ");
            probe_hex(r, 8);
            probe_ch('\n');
        }
    P_LONG("registers D2-D4 kept", mcall_kept == 0);
    CloseLibrary(lib);
    return 0;
}
