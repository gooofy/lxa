/*
 * Probe (Phase 281): what ends a gadget the user holds with the mouse, or an
 * active string gadget, other than its own release: a second press of the
 * select button, RemoveGList(), another window becoming active; and windows
 * that close while they are dragged or their menus are open.  "written":
 * Intuition changed the gadget after it was removed.
 */
#include "holdprobe.h"

int main(void)
{
    static struct Gadget copy;
    static struct StringInfo scopy;
    WORD i, t;
    LONG before;

    if (!hold_init())
        return 20;

    P_SECTION("the select button is pressed twice");
    for (i = 0; i < 3; i++) {
        setup();
        probe_s(names[i]);
        press_at(i);
        both("\n  press");
        state(&g[i]);
        down();
        both("  press");
        state(&g[i]);
        go(90, 28 + i * 20);
        both("  moved");
        state(&g[i]);
        up();
        both("  release");
        state(&g[i]);
        go(200, 26);
        both("  moved");
        state(&g[i]);
        up();
        both("  release");
        state(&g[i]);
        done();
    }

    for (t = 0; t < 3; t++) {
        P_SECTION(t == 0 ? "removed" : t == 1 ? "removed and added again" : "another gadget removed");
        for (i = t == 2; i < (t == 1 ? 1 : 3); i++) {
            setup();
            probe_s(names[i]);
            before = drawn();
            press_at(i);
            if (i == 0)
                up();
            both("\n  press");
            state(&g[i]);
            start(remover, w, t == 2 ? &g[0] : &g[i]);
            both(op_done ? "  removed" : "  RemoveGList() waits");
            if (i == 0)
                ps_kv("cursor", drawn() != before);
            state(&g[i]);
            copy = g[i];
            scopy = si;
            if (t == 1) {
                AddGList(w, &g[i], 0, 1, NULL);
                both("  added");
                state(&g[i]);
            }
            key(0x20);
            both("  key");
            state(&g[i]);
            go(90, 28 + i * 20);
            if (i)
                up();
            both(i ? "  moved, release" : "  moved");
            state(&g[i]);
            ActivateWindow(b);
            Delay(10);
            both("  B activated");
            state(&g[i]);
            if (t == 0 && i == 0) {
                copy.NextGadget = g[i].NextGadget;
                ps_kv(" written", memcmp(&copy, &g[i], sizeof(copy)) != 0 || memcmp(&scopy, &si, sizeof(si)) != 0);
                probe_ch('\n');
            }
            done();
        }
    }

    P_SECTION("string gadget, the button still down");
    for (t = 0; t < 2; t++) {
        setup();
        press_at(0);
        both("press");
        state(&g[0]);
        key(0x20);
        both("  key");
        state(&g[0]);
        if (t) {
            start(remover, w, &g[0]);
            both(op_done ? "  removed" : "  RemoveGList() waits");
        } else {
            ActivateWindow(b);
            Delay(10);
            both("  B activated");
        }
        state(&g[0]);
        up();
        Delay(10);
        both(t && op_done ? "  release, removed" : "  release");
        state(&g[0]);
        done();
    }

    for (t = 0; t < 2; t++) {
        P_SECTION(t ? "A's menus held, B activated, A closes" : "A dragged, B activated, A closes");
        setup();
        if (t)
            SetMenuStrip(w, &menu);
        go(100, 4);
        press(t ? IECODE_RBUTTON : IECODE_LBUTTON, TRUE);
        both("press");
        ActivateWindow(b);
        Delay(10);
        both("\nB activated");
        start(closer, w, NULL);
        w = NULL;
        both(op_done ? "\nclosed" : "\nCloseWindow() waits");
        key(0x20);
        both("\nkey");
        press(t ? IECODE_RBUTTON : IECODE_LBUTTON, FALSE);
        Delay(10);
        both(op_done ? "\nrelease, closed" : "\nrelease, waits");
        key(0x20);
        both("\nkey");
        probe_ch('\n');
        done();
    }

    CloseDevice((struct IORequest *)inp);
    return 0;
}
