/*
 * Probe (Task S12e): IEEEDPPow() with whole exponents.  3.1 multiplies there,
 * so the last bits are others than those of the exact power.  Compilers
 * calculate the constants of a program with it (DICE: 1.5e-10).
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

struct number { ULONG hi, lo; };

/* IEEEDPPow(): D0/D1 the number, D2/D3 the exponent */
void dppow(struct Library *base, const struct number *x, const struct number *y, struct number *r);
__asm__(
    "    .text\n"
    "    .globl _dppow\n"
    "_dppow:\n"
    "    movem.l d2-d7/a2-a6,-(sp)\n"
    "    move.l 48(sp),a6\n"
    "    move.l 52(sp),a0\n"
    "    movem.l (a0),d0-d1\n"
    "    move.l 56(sp),a0\n"
    "    movem.l (a0),d2-d3\n"
    "    jsr -90(a6)\n"
    "    move.l 60(sp),a0\n"
    "    movem.l d0-d1,(a0)\n"
    "    movem.l (sp)+,d2-d7/a2-a6\n"
    "    rts\n");

static const struct number num[] = {
    { 0x40240000UL, 0 },                        /* 10 */
    { 0x3fb99999UL, 0x9999999aUL },             /* 0.1 */
    { 0x40080000UL, 0 }, { 0xc01c0000UL, 0 },   /* 3, -7 */
    { 0x400921fbUL, 0x54442d18UL },             /* pi */
    { 0x3ff00000UL, 0x00100000UL },             /* a little more than 1 */
    { 0x3fefffffUL, 0xfff00000UL },             /* a little less */
    { 0x3ff00000UL, 0 }, { 0xbff00000UL, 0 },   /* 1, -1 */
    { 0x00100000UL, 0 }, { 0x7fefffffUL, 0xffffffffUL },    /* the ends of the range */
    { 0x7ff00000UL, 0 }, { 0xfff00000UL, 0 },   /* infinity */
    { 0xbff00000UL, 0x00100000UL },             /* a little less than -1 */
    { 0xbfefffffUL, 0xfff00000UL }              /* a little more */
};

/* From 2000 on the result is the exact power, for a positive number.  3.1 does not return for some
 * numbers with an exponent of 2^31 and more. */
static const struct number big[] = {
    { 0x408f4000UL, 0x00000000UL }, /* 1000 */
    { 0xc08f4000UL, 0x00000000UL }, /* -1000 */
    { 0x409f3400UL, 0x00000000UL }, /* 1997 */
    { 0xc09f3400UL, 0x00000000UL }, /* -1997 */
    { 0x409f3800UL, 0x00000000UL }, /* 1998 */
    { 0xc09f3800UL, 0x00000000UL }, /* -1998 */
    { 0x409f3c00UL, 0x00000000UL }, /* 1999 */
    { 0xc09f3c00UL, 0x00000000UL }, /* -1999 */
    { 0x409f4000UL, 0x00000000UL }, /* 2000 */
    { 0xc09f4000UL, 0x00000000UL }, /* -2000 */
    { 0x409f4400UL, 0x00000000UL }, /* 2001 */
    { 0xc09f4400UL, 0x00000000UL }, /* -2001 */
    { 0x409ffc00UL, 0x00000000UL }, /* 2047 */
    { 0xc09ffc00UL, 0x00000000UL }, /* -2047 */
    { 0x40f00010UL, 0x00000000UL }, /* 65537 */
    { 0xc0f00010UL, 0x00000000UL }, /* -65537 */
    { 0x412e8480UL, 0x00000000UL }, /* 1000000 */
    { 0x41dfffffUL, 0xffc00000UL }  /* 2147483647 */
};

/* the double of a small whole number */
static struct number whole(LONG n)
{
    struct number r = { 0, 0 };
    ULONG m = n < 0 ? -n : n, e = 1023 + 20;

    if (!m)
        return r;
    while (m < 0x100000UL) {
        m <<= 1;
        e--;
    }
    r.hi = (n < 0 ? 0x80000000UL : 0) | (e << 20) | (m & 0xfffffUL);
    return r;
}

static void line(struct Library *lib, const struct number *x, const struct number *y)
{
    struct number r;

    dppow(lib, x, y, &r);
    probe_hex(x->hi, 8);
    probe_hex(x->lo, 8);
    probe_ch(' ');
    probe_hex(y->hi, 8);
    probe_hex(y->lo, 8);
    probe_s(" = ");
    probe_hex(r.hi, 8);
    probe_hex(r.lo, 8);
    probe_ch('\n');
}

int main(void)
{
    struct Library *lib = OpenLibrary((STRPTR)"mathieeedoubtrans.library", 37);
    int i, j;

    if (!lib)
        return 20;
    P_SECTION("powers of 10");
    for (j = -330; j <= 310; j += j >= -40 && j < 40 ? 1 : 10) {
        struct number y = whole(j);

        line(lib, &num[0], &y);
    }
    P_SECTION("other numbers");
    for (i = 1; i < (int)(sizeof(num) / sizeof(num[0])); i++)
        for (j = -9; j <= 9; j++) {
            struct number y = whole(j);

            line(lib, &num[i], &y);
        }
    P_SECTION("large exponents");
    for (i = 0; i < (int)(sizeof(num) / sizeof(num[0])); i++)
        for (j = 0; j < (int)(sizeof(big) / sizeof(big[0])); j++)
            line(lib, &num[i], &big[j]);
    CloseLibrary(lib);
    return 0;
}
