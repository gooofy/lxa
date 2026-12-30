/*
 * Probe (Task S23): the options in the name of a CON: or RAW: window, one after
 * the other and together: when does the window open, with what flags and gadgets,
 * does it stay after Close(), and how must an option be written?
 */
#include "conopen.h"

#define T "CON:10/20/300/100/T/"
static const char *const names[] = {
    T "AUTO", T "WAIT", T "CLOSE", T "NOCLOSE", T "SMART", T "SIMPLE", T "INACTIVE", T "BACKDROP", T "NOBORDER",
    T "NODEPTH", T "NODRAG", T "NOSIZE", T "ICONIFY",
    /* together, and the other way round */
    T "AUTO/WAIT", T "AUTO/CLOSE/WAIT", T "WAIT/CLOSE", T "AUTO/NOCLOSE", T "NOCLOSE/AUTO", T "WAIT/NOCLOSE",
    T "CLOSE/NOCLOSE", T "NOCLOSE/CLOSE", T "SMART/SIMPLE", T "SIMPLE/SMART", T "AUTO/INACTIVE",
    T "BACKDROP/CLOSE", T "NOBORDER/CLOSE", T "BACKDROP/NOBORDER", T "NOSIZE/NODEPTH/NODRAG",
    "RAW:10/20/300/100/T/AUTO/WAIT",
    /* where the options begin */
    "CON:////AUTO/CLOSE", "CON://///AUTO/CLOSE", "CON:10/20/300/100//CLOSE", T "/CLOSE", T "CLOSE/",
    /* how they are written */
    T "wait/close", T " CLOSE", T "CLOS", T "CLOSEX", T "CLOSE FOO", T "AUTOX", T "WAITX", T "FOO/CLOSE", T "NOSMART",
    T "CLO/SE", NULL};

static const char *const zooms[] = {
    T "ALT30/40/200/60", T "ALT 30/40/200/60/CLOSE", T "ALT", T "ALT30", T "ALT30/40/200/CLOSE", T "ALT////CLOSE",
    T "ALTx/40/200/60", T "ALT-1/-1/200/60", T "ALT30/40/-1/-1", T "ALT30/40/20/20", T "ALT30/40/2000/2000",
    T "ALT500/200/300/100", T "ALT1/2/200/60/ALT30/40/250/70", NULL};

int main(void)
{
    int i;

    if (!open_intuition())
        return 20;
    for (i = 0; names[i]; i++)
        show_name(names[i], FALSE);
    for (i = 0; zooms[i]; i++)
        show_name(zooms[i], TRUE);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
