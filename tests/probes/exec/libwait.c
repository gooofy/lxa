/*
 * Probe (Phase 281): vectors of a disk library that open another one.
 * - Init opens another disk library;
 * - Open waits for a process that opens another disk library: Open runs in
 *   the opener, and nobody else has to wait for it.
 */
#include "liblife/openers.h"

int main(void)
{
    if (!setup())
        return 20;

    begin("Init opens another library", INIT_OPENS_ANOTHER);
    start("opener", opener0, 0);
    P_BOOL("the opener is back", reached(&g_done[0]));
    P_NULL("OpenLibrary", g_lib[0]);
    P_LONG("in Init (1 = opened)", g_nested);

    begin("Open waits for a child that opens another library", OPEN_WAITS_FOR_CHILD);
    start("opener", opener0, 0);
    P_BOOL("the child is back", reached(&g_child));
    P_LONG("child (1 = opened)", g_child);
    P_BOOL("the opener is back", reached(&g_done[0]));
    P_NULL("OpenLibrary", g_lib[0]);

    cleanup();
    return 0;
}
