/*
 * EasyRequest: a question with three answers; the texts take a string and two numbers.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;

int main(void)
{
    static struct EasyStruct question = {
        sizeof(struct EasyStruct), 0, (UBYTE *)"Full Disk",
        (UBYTE *)"There is no room on \"%s\"\nfor %ld files.\nWhat shall happen to them?",
        (UBYTE *)"Skip|Keep first %ld|Stop"
    };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    printf("answer %ld\n", (long)EasyRequest(NULL, &question, NULL, (ULONG)"Holiday", 214L, 96L));
    CloseLibrary(IntuitionBase);
    return 0;
}
