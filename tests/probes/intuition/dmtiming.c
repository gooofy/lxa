/*
 * Probe: the menu button in a window with a requester of SetDMRequest(): the
 * second press must come within the time of a double click.
 * When and with what do the menus come otherwise, and what does the window hear?
 */
#include "dmreq.h"

/* when do the menus come, or the window hears of it? */
static void timed(const char *what, WORD release, WORD key, WORD moved, WORD select, WORD clear)
{
    struct IntuiMessage *m;
    WORD t, was = -1;

    printf("%s\n", what);
    down();
    for (t = 3; t < 90; t++) {
        if (menus() != was) {
            was = menus();
            printf("  menus %d, %s\n", was, t < 6 ? "at once" : t < 15 ? "soon" : t < 50 ? "later" : "after a second");
        }
        while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
            printf("  heard %s %04x, %s\n", m->Class == IDCMP_MENUPICK ? "MENUPICK" : m->Class == IDCMP_MOUSEBUTTONS ?
                   "MOUSEBUTTONS" : m->Class == IDCMP_RAWKEY ? "RAWKEY" : m->Class == IDCMP_MENUVERIFY ? "MENUVERIFY" :
                   m->Class == IDCMP_REQVERIFY ? "REQVERIFY" : "other",
                   m->Code, t < 6 ? "at once" : t < 15 ? "soon" : t < 50 ? "later" : "after a second");
            ReplyMsg((struct Message *)m);
        }
        if (t == release)
            event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        if (t == key)
            event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
        if (t == key + 2)
            event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
        if (t == moved)
            event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, IEQUALIFIER_RBUTTON, 70, 110);
        if (t == select)
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
        if (t == select + 2)
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        if (t == clear)
            printf("  ClearDMRequest() %d\n", ClearDMRequest(g_a) != 0);
        Delay(1);
    }
    if (release < 0)
        up();
    printf("  input goes on %d\n", finish_events());
    move(60, 100, 0);
    finish_events();
    SetDMRequest(g_a, init(&g_dm, 0));
    heard();
    Delay(60);
}

static void timing(void)
{
    struct Preferences prefs;

    GetPrefs(&prefs, sizeof(prefs));
    printf("double click %ld.%06ld\n", prefs.DoubleClick.tv_secs, prefs.DoubleClick.tv_micro);
    heard();
    timed("held", -1, -9, -9, -9, -9);
    timed("released", 6, -9, -9, -9, -9);
    timed("held, a key", -1, 10, -9, -9, -9);
    timed("released, then a key", 6, 12, -9, -9, -9);
    timed("held and moved", -1, -9, 10, -9, -9);
    timed("released, then moved", 6, -9, 12, -9, -9);
    timed("held, the select button", -1, -9, -9, 10, -9);
    timed("released, then the select button", 6, -9, -9, 12, -9);
    timed("held, then cleared", -1, -9, -9, -9, 10);
    timed("released, then cleared", 6, -9, -9, -9, 12);
    ModifyIDCMP(g_a, g_a->IDCMPFlags | IDCMP_MENUVERIFY);
    timed("IDCMP_MENUVERIFY, held", -1, -9, -9, -9, -9);
    timed("IDCMP_MENUVERIFY, released", 6, -9, -9, -9, -9);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~IDCMP_MENUVERIFY);
}

int main(void)
{
    if (!setup())
        return 20;
    heard();
    SetDMRequest(g_a, init(&g_dm, 0));
    timing();
    cleanup();
    return 0;
}
