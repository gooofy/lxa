/* Probe: who gets a press in the title bar of a backdrop window, which has no drag bar */
#include "barpress.h"

int main(void)
{
    if (!bar_begin())
        return 20;
    matrix("backdrop", WFLG_BACKDROP | WFLG_DRAGBAR, "Title");
    matrix("backdrop borderless", WFLG_BACKDROP | WFLG_BORDERLESS | WFLG_DRAGBAR, NULL);
    return bar_end();
}
