/*
 * BuildList: the stops of a tram line in an exec list, and the functions that change it.
 *
 * Returns 10 if the list is not as expected after one of them.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/lists.h>
#include <exec/nodes.h>

#include <clib/alib_protos.h>
#include <clib/exec_protos.h>

#include "../check.h"

static struct Node
    g_airport = { .ln_Name = "Airport", .ln_Pri = 50 },
    g_bridge  = { .ln_Name = "Bridge",  .ln_Pri = 40 },
    g_castle  = { .ln_Name = "Castle",  .ln_Pri = 30 },
    g_docks   = { .ln_Name = "Docks",   .ln_Pri = 20 },
    g_bridge2 = { .ln_Name = "Bridge",  .ln_Pri = 30 };

/* The names' first letters from the head to the tail must be `want`, and the way back the same. */
static void check_line(const char *what, const struct List *line, const char *want)
{
    const struct Node *stop;
    char there[16];
    int n = 0;
    BOOL same = TRUE;

    for (stop = line->lh_Head; stop->ln_Succ && n < (int)sizeof(there) - 1; stop = stop->ln_Succ)
        there[n++] = stop->ln_Name[0];
    there[n] = 0;
    for (stop = line->lh_TailPred; stop->ln_Pred && n > 0; stop = stop->ln_Pred)
        same = same && stop->ln_Name[0] == there[--n];
    check_text(what, there, want);
    if (!same || n || stop->ln_Pred)
        check_text("  the way back", "another", "the same");
}

int main(void)
{
    struct List line;
    struct Node *stop;

    NewList(&line);
    check_line("NewList", &line, "");
    check_true("RemHead and RemTail find nothing", !RemHead(&line) && !RemTail(&line));

    AddTail(&line, &g_castle);
    AddTail(&line, &g_docks);
    AddHead(&line, &g_airport);
    check_line("AddTail twice, AddHead", &line, "ACD");
    Insert(&line, &g_bridge, &g_airport);
    check_line("Insert", &line, "ABCD");
    Enqueue(&line, &g_bridge2);
    check_line("Enqueue, behind the Castle with the same priority", &line, "ABCBD");

    stop = FindName(&line, (STRPTR)"Bridge");
    check_true("FindName finds the first Bridge", stop == &g_bridge);
    check_true("and the second one behind it", stop && FindName((struct List *)stop, (STRPTR)"Bridge") == &g_bridge2);
    check_true("but no Museum", !FindName(&line, (STRPTR)"Museum"));

    Remove(&g_bridge);
    check_line("Remove", &line, "ACBD");
    check_true("RemHead takes the Airport", RemHead(&line) == &g_airport);
    check_true("RemTail takes the Docks", RemTail(&line) == &g_docks);
    check_line("what is left", &line, "CB");
    Enqueue(&line, &g_bridge);
    Enqueue(&line, &g_docks);
    Enqueue(&line, &g_airport);
    check_line("Enqueue by priority", &line, "ABCBD");
    return g_rc;
}
