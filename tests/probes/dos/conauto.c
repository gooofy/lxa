/*
 * Probe (Task S23): a CON: window with AUTO.  Which call opens it, what do the
 * close gadget and Ctrl-\ do, while a Read() waits or while nobody does, does it
 * come back and where, and what becomes of what was typed before?
 */
#include "consteps.h"

int main(void)
{
    if (!open_intuition())
        return 20;
    one_case("CON:10/20/300/100/calls/AUTO", "qsfmM?");
    one_case("CON:10/20/300/100/nothing/AUTO", "0");
    one_case("CON:10/20/300/100/again/AUTO", "wvgcwg");
    one_case("CON:10/20/300/100/keys/AUTO", "wbran=");
    one_case("CON:10/20/300/100/reads/AUTO", "rc=c");
    one_case("CON:10/20/300/100/half/AUTO", "wrac=");
    one_case("CON:10/20/300/100/typed/AUTO", "wanac?rr");
    one_case("CON:10/20/300/100/waits/AUTO", "wpc.");
    one_case("CON:10/20/300/100/info/AUTO", "icrw");
    one_case("CON:10/20/300/100/star/AUTO", "*xwcw");
    one_case("CON:10/20/300/100/no gadget/AUTO/NOCLOSE", "wb");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
