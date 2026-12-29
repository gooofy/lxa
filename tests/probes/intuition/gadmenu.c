/*
 * The menu button while the user holds a gadget: there are no menus then, and nobody
 * waits, but a string gadget ends first.  Also with WFLG_RMBTRAP.
 */
#include "chord.h"

int main(void)
{
    int kind, trap;

    if (!chord_begin())
        return 20;
    for (kind = K_BOOL; kind <= K_CLOSE; kind++) {
        for (trap = 0; trap < 2; trap++) {
            if (trap) {
                printf("RMBTRAP, ");
                g_a->Flags |= WFLG_RMBTRAP;
            }
            if (!chord(kind, FALSE, FALSE, "Request", c_ask_b, FALSE, TRUE))
                return 0;
            if (trap)
                printf("RMBTRAP, ");
            if (!chord(kind, FALSE, TRUE, "EndRequest", c_end_b, FALSE, TRUE))
                return 0;
            g_a->Flags &= ~WFLG_RMBTRAP;
        }
    }
    chord_end();
    return 0;
}
