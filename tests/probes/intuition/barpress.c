/* Probe: who gets a press in the title bar, with a drag bar and without */
#include "barpress.h"

int main(void)
{
    if (!bar_begin())
        return 20;
    matrix("drag bar", WFLG_DRAGBAR, NULL);
    matrix("no drag bar", 0, "Title");
    return bar_end();
}
