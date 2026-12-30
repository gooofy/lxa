#ifndef LXA_LOCALEBASE_H
#define LXA_LOCALEBASE_H

/*
 * What the localized RawDoFmt() in exec needs of locale.library: 3.1's library puts
 * a RawDoFmt() of its own into exec.library, lxa's is in the ROM and looks at the
 * default locale here (probe exec/rdflocale).
 */

#include <exec/types.h>
#include <libraries/locale.h>

#define LXA_LOCALEBASE_MAGIC 0x4c4c4f43UL       /* "LLOC" */

/* the beginning of the library base; LXA_OVERRIDE may have loaded another
 * locale.library, which does not have the magic number */
struct LxaLocaleBase
{
    struct LocaleBase  lb;
    ULONG              magic;
    struct Locale     *def;             /* the default locale (OpenLocale(NULL)):
                                         * built in, or installed by IPrefs with
                                         * LocalePrefsUpdate() */
};

/* The digits of value, written backwards from *pstart, which is moved to the first;
 * grouped as `locale` says, not at all for NULL.  TRUE when a separator was put in. */
static inline BOOL lxa_group_digits(const struct Locale *locale, ULONG value, char **pstart)
{
    char *p = *pstart;
    const UBYTE *grouping = locale ? locale->loc_Grouping : NULL;
    const char *sep = locale ? (const char *)locale->loc_GroupSeparator : NULL;
    LONG gsize = (grouping && grouping[0] && grouping[0] != 255) ? grouping[0] : 0;
    LONG gi = 0, n = 0;
    BOOL inserted = FALSE;

    do
    {
        if (gsize && n == gsize)
        {
            LONG sl = 0;

            while (sep && sep[sl])
                sl++;
            while (sl > 0)
                *--p = sep[--sl];
            inserted = TRUE;
            n = 0;
            if (grouping[gi + 1] == 255)
                gsize = 0;
            else if (grouping[gi + 1] != 0)
                gsize = grouping[++gi];
        }
        *--p = (char)('0' + value % 10);
        value /= 10;
        n++;
    } while (value);

    *pstart = p;
    return inserted;
}

#endif
