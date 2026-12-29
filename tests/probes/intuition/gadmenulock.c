/*
 * Calls while the user holds a gadget and the menu button, also by a task that has
 * locked the window's layer: input.device needs that to draw the gadget.  (With the
 * menu button first and a layer locked 3.1 hangs.)
 */
#include "chord.h"

int main(void)
{
    static const struct {
        const char *name;
        void (*call)(void);
    } calls[] = { { "OpenWindow", c_open }, { "CloseWindow", c_close }, { "Request", c_ask_b },
                  { "EndRequest", c_end_b }, { "OpenScreen", c_oscreen }, { "CloseScreen", c_cscreen } };
    int i;

    if (!chord_begin())
        return 20;
    for (i = 0; i < 6; i++)
        if (!chord(K_BOOL, FALSE, FALSE, calls[i].name, calls[i].call, TRUE, FALSE))
            return 0;
    for (i = 0; i < 6; i++)
        if (!chord(i & 1 ? K_CLOSE : K_OWN, FALSE, TRUE, calls[i].name, calls[i].call, TRUE, FALSE))
            return 0;
    for (i = 0; i < 6; i++)
        if (!chord(K_BOOL, TRUE, FALSE, calls[i].name, calls[i].call, FALSE, FALSE))
            return 0;
    for (i = 4; i < 6; i++)
        if (!chord(K_ACTIVE, FALSE, FALSE, calls[i].name, calls[i].call, FALSE, TRUE))
            return 0;
    chord_end();
    return 0;
}
