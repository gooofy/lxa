/*
 * Probe (Task S23): the numbers in the name of a CON: window.  Which are taken,
 * what stands for one that is missing, empty or no number, and where does a
 * window go that does not fit on its screen?
 */
#include "conopen.h"

static const char *const names[] = {
    "CON:", "CON:/", "CON:///", "CON:////", "CON:10", "CON:10/20", "CON:10/20/300", "CON:10/20/300/100", "CON:T",
    "CON:AUTO", "CON:x/y/300/100/T",
    /* below zero, zero, small, large */
    "CON:10/20/-1/-1/T", "CON:-1/-1/300/100/T", "CON:-20/20/300/100/T", "CON:10/20/-2/-2/T", "CON:10/20/300/-1/T",
    "CON:10/20/0/-1/T", "CON:10/20/300/0/T", "CON:10/20/300/49/T", "CON:10/20/79/100/T", "CON:639/255/300/100/T",
    "CON:700/300/300/100/T", "CON:10/20/30000/30000/T",
    /* more than 16 bits */
    "CON:40000/20/300/100/T", "CON:65546/20/300/100/T", "CON:10/20/300/65636/T", "CON:10/20/100000/100/T",
    /* no numbers */
    "CON:+10/20/300/100/T", "CON: 10/20/300/100/T", "CON:\t10/20/300/100/T", "CON:10/ /300/100/T",
    "CON:10/20/ /100/T", "CON:10/20/300/ /T", "CON:10 /20/300/100/T", "CON:10x/20/300/100/T",
    "CON:0x10/20/300/100/T", "CON:010/20/300/100/T", "CON:10/20/abc/100/T", "CON:10/20/300/abc/T",
    "CON:10/20/300/100x/T", "CON:10/20/300/-/T", NULL};

int main(void)
{
    int i;

    if (!open_intuition())
        return 20;
    for (i = 0; names[i]; i++)
        show_name(names[i], FALSE);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
