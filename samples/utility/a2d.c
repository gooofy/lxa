/*
 * A2D: dates and the seconds since 1978, back and forth, with utility.library.
 *
 * Returns 10 if one of the two is wrong.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <utility/date.h>

#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/utility_protos.h>

#include "../check.h"

struct Library *UtilityBase;

static const struct { ULONG seconds; const char *date; } g_dates[] =
{
    {          0, "Sun 1978-01-01 00:00:00" },
    {  238534200, "Tue 1985-07-23 19:30:00" },
    {  694223999, "Fri 1999-12-31 23:59:59" },
    {  699364801, "Tue 2000-02-29 12:00:01" },
};

static void write_date(char *to, const struct ClockData *date)
{
    static const char days[] = "SunMonTueWedThuFriSat";

    sprintf(to, "%.3s %04u-%02u-%02u %02u:%02u:%02u", days + 3 * (date->wday % 7), date->year, date->month,
            date->mday, date->hour, date->min, date->sec);
}

/* the date of `seconds` in `text`; its way back must lead there again */
static void convert(ULONG seconds, char *text)
{
    struct ClockData date;

    Amiga2Date(seconds, &date);
    write_date(text, &date);
    printf("%lu: %s\n", (unsigned long)seconds, text);
    check("  CheckDate", CheckDate(&date), seconds);
    check("  Date2Amiga", Date2Amiga(&date), seconds);
}

int main(void)
{
    struct ClockData never = { .mday = 30, .month = 2, .year = 1992 };
    struct DateStamp stamp;
    char text[40];
    int i;

    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (!UtilityBase)
        return 20;
    for (i = 0; i < (int)(sizeof(g_dates) / sizeof(g_dates[0])); i++)
    {
        convert(g_dates[i].seconds, text);
        check_true("  Amiga2Date", !strcmp(text, g_dates[i].date));
    }
    check("CheckDate of a 30th of February", CheckDate(&never), 0);

    DateStamp(&stamp);
    convert((stamp.ds_Days * 1440 + stamp.ds_Minute) * 60 + stamp.ds_Tick / TICKS_PER_SECOND, text);
    CloseLibrary(UtilityBase);
    return g_rc;
}
