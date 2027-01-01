/*
 * FFPTrans: sine, cosine, root, power and logarithm of mathtrans.library.
 *
 * Returns 10 if a result is more than a ten-thousandth away from the right one.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>

#include <clib/exec_protos.h>
#include <clib/mathffp_protos.h>
#include <clib/mathtrans_protos.h>

#include "../check.h"

struct Library *MathBase, *MathTransBase;

#define ONE 10000       /* numbers are written as ten-thousandths here */

static FLOAT make(LONG n)
{
    return SPDiv(SPFlt(ONE), SPFlt(n));
}

static void check_near(const char *what, FLOAT got, LONG want)
{
    LONG n = SPFix(SPMul(got, SPFlt(ONE)));

    if (n >= want - 1 && n <= want + 1)
        printf("%s: about %ld\n", what, (long)want);
    else
        check(what, n, want);
}

int main(void)
{
    static const struct { LONG angle, sine, cosine; } circle[] =
    {
        { 0, 0, ONE }, { 5236, 5000, 8660 }, { 15708, ONE, 0 }, { 20944, 8660, -5000 }, { -7854, -7071, 7071 },
    };
    static const LONG numbers[] = { 2500, ONE, 20000, 27183, 90000 };
    int i;

    MathBase = OpenLibrary((STRPTR)"mathffp.library", 0);
    MathTransBase = OpenLibrary((STRPTR)"mathtrans.library", 0);
    if (MathBase && MathTransBase)
    {
        for (i = 0; i < (int)(sizeof(circle) / sizeof(circle[0])); i++)
        {
            printf("-- angle %ld\n", (long)circle[i].angle);
            check_near("SPSin", SPSin(make(circle[i].angle)), circle[i].sine);
            check_near("SPCos", SPCos(make(circle[i].angle)), circle[i].cosine);
        }
        for (i = 0; i < (int)(sizeof(numbers) / sizeof(numbers[0])); i++)
        {
            FLOAT x = make(numbers[i]), root = SPSqrt(x);

            printf("-- number %ld\n", (long)numbers[i]);
            check_near("SPSqrt, squared", SPMul(root, root), numbers[i]);
            check_near("SPExp of SPLog", SPExp(SPLog(x)), numbers[i]);
        }
        printf("-- powers\n");
        check_near("root of 9", SPSqrt(SPFlt(9)), 3 * ONE);
        check_near("e", SPExp(SPFlt(1)), 27183);
        check_near("logarithm of 2", SPLog(SPFlt(2)), 6931);
        check_near("SPPow: 2 to the 5th", SPPow(SPFlt(5), SPFlt(2)), 32 * ONE);
        check_near("9 to the 1/2th", SPPow(make(5000), SPFlt(9)), 3 * ONE);
        check_near("4 to the -1st", SPPow(SPFlt(-1), SPFlt(4)), 2500);
    }
    else
        g_rc = 20;
    if (MathTransBase)
        CloseLibrary(MathTransBase);
    if (MathBase)
        CloseLibrary(MathBase);
    return g_rc;
}
