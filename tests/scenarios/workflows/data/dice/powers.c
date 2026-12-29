/*
 *  Whole powers in single precision: AmigaOS 3.1 multiplies up to a limit
 *  that depends on the number's sign, and is less exact there.
 */
#include <stdio.h>
#include <clib/exec_protos.h>
#include <clib/mathieeesingbas_protos.h>
#include <clib/mathieeesingtrans_protos.h>

struct Library *MathIeeeSingBasBase, *MathIeeeSingTransBase;

unsigned long numbers[] = { 0x3F804189, 0x3F7EB852, 0xBF804189, 0xBF7F7CEE, 0xBF800001, 0 };
long exponents[] = { 3, 100, 1999, 2000, 2001, 16777215, 16777216, 0 };

main()
{
    int i, j, sign;
    float result;

    MathIeeeSingBasBase = OpenLibrary("mathieeesingbas.library", 0);
    MathIeeeSingTransBase = OpenLibrary("mathieeesingtrans.library", 0);
    for (i = 0; numbers[i]; ++i) {
        for (sign = 1; sign >= -1; sign -= 2) {
            printf("%08lx to %c", numbers[i], sign < 0 ? '-' : '+');
            for (j = 0; exponents[j]; ++j) {
                result = IEEESPPow(IEEESPFlt(sign * exponents[j]), *(float *)&numbers[i]);
                printf(" %ld:%08lx", exponents[j], *(unsigned long *)&result);
            }
            printf("\n");
        }
    }
    CloseLibrary(MathIeeeSingTransBase);
    CloseLibrary(MathIeeeSingBasBase);
    return 0;
}
