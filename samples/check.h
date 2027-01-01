/*
 * check.h: for samples that test themselves.
 *
 * Each check prints a value, and what was expected if that is something else.  main() returns
 * g_rc: 0, or 10 after a check that failed.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#ifndef CHECK_H
#define CHECK_H

#include <exec/types.h>

#include <stdio.h>
#include <string.h>

static int g_rc;

static void check(const char *what, LONG got, LONG want)
{
    printf("%s: %ld\n", what, (long)got);
    if (got != want)
    {
        printf("  expected: %ld\n", (long)want);
        g_rc = 10;
    }
}

static void check_text(const char *what, const char *got, const char *want)
{
    printf("%s: %s\n", what, got);
    if (strcmp(got, want))
    {
        printf("  expected: %s\n", want);
        g_rc = 10;
    }
}

/* for what is different on each machine */
static void check_true(const char *what, BOOL ok)
{
    printf("%s: %s\n", what, ok ? "yes" : "NO");
    if (!ok)
        g_rc = 10;
}

#endif
