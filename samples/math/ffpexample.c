/*
 * FFPExample: mathffp.library calculates with whole numbers, and C says whether it is right.
 *
 * A number of this format is in a FLOAT, but C's own floats are another format: nothing but
 * the library may calculate with it, compare or convert it.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>

#include <clib/exec_protos.h>
#include <clib/mathffp_protos.h>

#include "../check.h"

struct Library *MathBase;

static ULONG bits(FLOAT number)
{
    union { FLOAT number; ULONG bits; } both = { number };

    return both.bits;
}

static LONG sign(LONG n)
{
    return n > 0 ? 1 : n < 0 ? -1 : 0;
}

static LONG size(LONG n)
{
    return n < 0 ? -n : n;
}

static void one_number(LONG n)
{
    FLOAT f = SPFlt(n);

    printf("-- %ld\n", (long)n);
    check("SPTst", SPTst(f), sign(n));
    check("SPAbs", SPFix(SPAbs(f)), size(n));
    check("SPNeg", SPFix(SPNeg(f)), -n);
    check("and back", SPFix(f), n);
}

/* SPSub() and SPDiv() take the second argument first: SPSub(b, a) is a - b */
static void two_numbers(LONG a, LONG b)
{
    FLOAT fa = SPFlt(a), fb = SPFlt(b);

    printf("-- %ld and %ld\n", (long)a, (long)b);
    check("SPCmp", SPCmp(fa, fb), sign(a - b));
    check("SPMul", SPFix(SPMul(fa, fb)), a * b);
    if (b)
        check("SPDiv, cut off", SPFix(SPDiv(fb, fa)), a / b);
    check("SPSub", SPFix(SPSub(fb, fa)), a - b);
    check("SPAdd", SPFix(SPAdd(fa, fb)), a + b);
}

int main(void)
{
    static const LONG numbers[] = { 0, 1, -1, 77, -1000, 1000000 };
    static const WORD pairs[][2] = { { 12, 5 }, { -7, 2 }, { 9, -3 }, { -1000, -24 }, { 6, 6 }, { 0, 1 }, { 1, 0 },
                                     { 0, 0 } };
    int i;

    MathBase = OpenLibrary((STRPTR)"mathffp.library", 0);
    if (!MathBase)
        return 20;
    for (i = 0; i < (int)(sizeof(pairs) / sizeof(pairs[0])); i++)
        two_numbers(pairs[i][0], pairs[i][1]);
    for (i = 0; i < (int)(sizeof(numbers) / sizeof(numbers[0])); i++)
        one_number(numbers[i]);

    printf("-- the format\n");      /* 24 bits from 1/2 to 1, a sign, the power of two + 64 */
    check_true("0 is 00000000", bits(SPFlt(0)) == 0);
    check_true("1 is 80000041", bits(SPFlt(1)) == 0x80000041);
    check_true("-3/4 is c00000c0", bits(SPDiv(SPFlt(4), SPFlt(-3))) == 0xc00000c0);
    CloseLibrary(MathBase);
    return g_rc;
}
