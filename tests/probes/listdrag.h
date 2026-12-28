/* listdrag.h - the drags of the probes gadtools/listheld, listkinds, listidcmp */
#include "gtheld.h"

static void over_lines(void)
{
    hold("over lines", 50, LINE(1));
    wait(1);
    to("line 4", 50, LINE(4));
    wait(2);
    to("line 2", 50, LINE(2));
    wait(1);
    release();
}

static void below(void)
{
    hold("below", 50, LINE(7));
    wait(1);
    to("out", 50, 105);
    wait(3);
    release();
}

static void above(void)
{
    hold("above", 50, LINE(2));
    wait(1);
    to("out", 50, 12);
    wait(2);
    release();
}
