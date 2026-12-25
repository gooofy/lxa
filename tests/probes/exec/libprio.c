/*
 * Probe (Phase 281): an opener of priority -5 while a task of priority 0
 * computes: its library is loaded at priority 0, and others after it.
 */
#include "liblife/openers.h"

static volatile LONG g_stop;

static void hog(void)
{
    volatile LONG n = 0;

    while (!g_stop)
        n++;
}

int main(void)
{
    if (!setup())
        return 20;

    SetTaskPri(FindTask(NULL), 2);          /* above the one that computes */
    begin("priority -5, a task of priority 0 computes", INIT_DELAYS);
    start("opener", opener0, -5);
    P_BOOL("Init runs", reached(&g_inits));
    start("hog", hog, 0);
    start("opener", opener1, 1);
    P_BOOL("another opener is back", reached(&g_done[1]));
    P_NULL("OpenLibrary", g_lib[1]);
    P_BOOL("Init has ended", reached(&g_ended));
    g_stop = 1;
    P_BOOL("the first is back", reached(&g_done[0]));
    P_NULL("OpenLibrary", g_lib[0]);

    cleanup();
    return 0;
}
