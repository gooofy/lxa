/*
 * IStr: utility.library compares without regard to case, and knows the capitals of Latin-1.
 *
 * Returns 10 if a comparison or a letter is wrong.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>

#include <clib/exec_protos.h>
#include <clib/utility_protos.h>

#include "../check.h"

struct Library *UtilityBase;

static LONG sign(LONG n)
{
    return n > 0 ? 1 : n < 0 ? -1 : 0;
}

/* length 0: all of it, with Stricmp() */
static void compare(const char *a, const char *b, LONG length, LONG want)
{
    LONG result = length ? Strnicmp((STRPTR)a, (STRPTR)b, length) : Stricmp((STRPTR)a, (STRPTR)b);
    char what[60];

    if (length)
        sprintf(what, "%s, %s, %ld letters", a, b, (long)length);
    else
        sprintf(what, "%s, %s", a, b);
    check(what, sign(result), want);
}

static void change_case(const char *text, const char *upper, const char *lower)
{
    char up[32], low[32];
    int i;

    for (i = 0; text[i]; i++)
    {
        up[i] = ToUpper((UBYTE)text[i]);
        low[i] = ToLower((UBYTE)text[i]);
    }
    up[i] = low[i] = 0;
    check_text("ToUpper", up, upper);
    check_text("ToLower", low, lower);
}

int main(void)
{
    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (!UtilityBase)
        return 20;
    compare("Workbench", "WORKBENCH", 0, 0);
    compare("workbench", "Worm", 0, -1);
    compare("Zorro", "amiga", 0, 1);
    compare("disk", "DISKFONT", 0, -1);
    compare("disk", "DISKFONT", 4, 0);
    compare("disk", "DISKFONT", 5, -1);
    compare("Gr\xfc\xdf""e", "GR\xdc\xdf""E", 0, 0);
    change_case("Blitter 24 @[`{", "BLITTER 24 @[`{", "blitter 24 @[`{");
    change_case("\xc4pfel, caf\xe9, 3 \xd7 4", "\xc4PFEL, CAF\xc9, 3 \xd7 4", "\xe4pfel, caf\xe9, 3 \xf7 4");
    CloseLibrary(UtilityBase);
    return g_rc;
}
