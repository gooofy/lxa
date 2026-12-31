/*
 * Probe: whose mouse pointer is shown?  That of the active window, wherever its
 * screen is, whatever the user holds, and the default one without an active window.
 */
#include "pointer.h"

static struct IntuiText text = { 1, 0, JAM1, 0, 0, NULL, (UBYTE *)"Item", NULL };
static struct MenuItem item = { NULL, 0, 0, 60, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &text, NULL, 0, NULL, 0 };
static struct Menu menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &item, 0, 0, 0, 0 };

static void activate(struct Window *w, const char *label)
{
    ActivateWindow(w);
    Delay(5);
    p_shown(label);
}

int main(void)
{
    struct Screen *s1, *s2;
    struct Window *a, *b;
    struct Requester req;

    if (!pointer_begin())
        return 20;
    s1 = pointer_screen(HIRES_KEY, 2);
    mouse_to(s1, 400, 150);
    p_shown("a screen without a window");
    a = pointer_window(s1, 0, TRUE);
    p_shown("A opened");
    SetPointer(a, g_a, 16, 16, -1, 0);
    p_shown("A's set");

    P_SECTION("two windows");
    b = pointer_window(s1, 200, FALSE);
    SetPointer(b, g_b, 16, 16, -1, 0);
    p_shown("B's set, A active");
    activate(b, "B active");
    SetPointer(a, g_c, 16, 16, -1, 0);
    p_shown("A's changed, B active");
    activate(a, "A active");
    ClearPointer(b);
    p_shown("B's cleared");
    activate(b, "B active");
    SetPointer(b, g_b, 16, 16, -1, 0);
    p_shown("B's set");
    CloseWindow(b);
    Delay(5);
    p_shown("B closed");
    P_BOOL("A active", IntuitionBase->ActiveWindow == a);
    b = pointer_window(s1, 200, TRUE);
    p_shown("another one opened");
    CloseWindow(b);
    Delay(5);
    p_shown("and closed");
    mouse_to(s1, 400, 150);
    button(IECODE_LBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    P_NULL("a click beside them, active", IntuitionBase->ActiveWindow);
    p_shown("no window active");
    activate(a, "A active");

    P_SECTION("screens");
    s2 = pointer_screen(LORES_KEY, 2);
    Delay(5);
    p_shown("one in front");
    mouse_to(s2, 50, 60);
    p_shown("the pointer moves there");
    p_sprite("lores", 0);
    b = pointer_window(s2, 0, FALSE);
    SetPointer(b, g_b, 16, 16, -1, 0);
    p_shown("B there, A active");
    activate(b, "B active");
    ScreenToBack(s2);
    Delay(5);
    p_shown("B's screen behind");
    activate(a, "A active");
    ScreenToFront(s2);
    Delay(5);
    p_shown("A's screen behind");
    CloseWindow(b);
    CloseScreen(s2);
    Delay(5);
    p_shown("the other one closed");
    activate(a, "A active");

    P_SECTION("held");
    SetMenuStrip(a, &menu);
    mouse_to(s1, 20, 5);
    button(IECODE_RBUTTON);
    p_shown("the menu");
    SetPointer(a, g_a, 16, 16, -1, 0);
    p_shown("set meanwhile");
    button(IECODE_RBUTTON | IECODE_UP_PREFIX);
    p_shown("released");
    ClearMenuStrip(a);
    mouse_to(s1, 100, 34);
    button(IECODE_LBUTTON);
    mouse_to(s1, 120, 60);
    p_shown("the window's frame");
    ClearPointer(a);
    p_shown("cleared meanwhile");
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    p_shown("released");

    P_SECTION("requester");
    SetPointer(a, g_a, 16, 16, -1, 0);
    InitRequester(&req);
    req.LeftEdge = 10;
    req.TopEdge = 20;
    req.Width = 50;
    req.Height = 20;
    if (Request(&req, a))
    {
        Delay(3);
        p_shown("there");
        SetPointer(a, g_b, 16, 16, -1, 0);
        p_shown("set");
        EndRequest(&req, a);
        p_shown("gone");
    }

    P_SECTION("end");
    CloseWindow(a);
    p_shown("A closed");
    CloseScreen(s1);
    p_shown("its screen closed");
    pointer_end();
    return 0;
}
