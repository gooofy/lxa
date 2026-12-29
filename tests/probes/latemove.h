/* Which event tells a window of a move (probes intuition/latemove, latebutton). */
#include "ptrevent.h"

/* the messages; ticks once, and only where one is certain */
static void heard(const char *what)
{
    struct IntuiMessage *m;
    WORD tx = -1;

    probe_s("  ");
    probe_s(what);
    probe_ch(':');
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class != IDCMP_INTUITICKS || (m->MouseX != tx && strstr(what, "later"))) {
            probe_s(m->Class == IDCMP_MOUSEBUTTONS ? " button" : m->Class == IDCMP_MOUSEMOVE ? " move" : m->Class == IDCMP_RAWKEY ? " key" :
                    m->Class == IDCMP_INTUITICKS ? " tick" : " other");
            probe_ch('(');
            ps_kv("x", m->MouseX);
            ps_kv("y", m->MouseY);
            probe_ch(')');
        }
        if (m->Class == IDCMP_INTUITICKS)
            tx = m->MouseX;
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
}

/* which event brings the move: script characters r (ReportMouse(TRUE)), o
 * (ReportMouse(FALSE)), p (press), u (release), m (move), b (back to where
 * it was), k (a key), R (the right button), I and i (ModifyIDCMP() with and
 * without IDCMP_MOUSEMOVE) */
static void run(const char *what, BOOL report, ULONG more)
{
    const ULONG base = IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY;
    WORD x = 60;

    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 20, WA_Width, 240, WA_Height, 100, WA_Title, (ULONG)"M",
                       WA_Activate, TRUE, WA_ReportMouse, report, WA_RMBTrap, TRUE,
                       WA_IDCMP, base | more, TAG_END);
    if (!w)
        return;
    if (!more)
        probe_s("no IDCMP_MOUSEMOVE, ");
    probe_s(report ? "on, " : "off, ");
    probe_s(what);
    probe_ch('\n');
    Delay(10);
    go(60, 60);
    heard("start");
    for (; *what; what++) {
        char t[2] = { *what, 0 };

        switch (*what) {
        case 'r': ReportMouse(TRUE, w); Delay(2); break;
        case 'o': ReportMouse(FALSE, w); Delay(2); break;
        case 'I': ModifyIDCMP(w, base | IDCMP_MOUSEMOVE); Delay(2); break;
        case 'i': ModifyIDCMP(w, base); Delay(2); break;
        case 'p': button(TRUE); break;
        case 'u': button(FALSE); break;
        case 'm': go(x += 10, 60); break;
        case 'b': go(60, 60); break;
        case 'k': event(IECLASS_RAWKEY, 0x45, 0, 0, 0); event(IECLASS_RAWKEY, 0xc5, 0, 0, 0); break;
        case 'R': event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
                  event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0); break;
        }
        heard(t);
    }
    CloseWindow(w);
    w = NULL;
}
