/*
 * Probe (Task S23): the option SCREEN in the name of a CON: window: how is the
 * name of the screen written, what if there is none of that name, and which
 * screen's size counts?  "*" is the frontmost screen, if that is a public one.
 */
#include "conopen.h"
#include <intuition/screens.h>

#define T "CON:10/20/300/100/T/"
static const char *const names[] = {
    T "CLOSE", T "SCREENS23PUB", T "SCREEN S23PUB", T "SCREEN  S23PUB", T "SCREEN s23pub", T "SCREENS23PUB/CLOSE",
    T "CLOSE/SCREENS23PUB", T "SCREENnosuch/SCREENS23PUB", T "SCREEN S23PUB x", T "SCREEN \"S23PUB\"",
    T "SCREENWorkbench", T "SCREEN CONSOLE", T "AUTO/SCREENS23PUB",
    "CON:500/300/300/100/T/SCREENS23PUB", "CON:/300//400/T/SCREENS23PUB", NULL};
static const char *const defaults[] = {
    T, T "SCREEN", T "SCREENnosuch", T "SCREENWorkbench", "CON:10/20/300/-1/T", "CON:10/20/300/-1/T/SCREENnosuch", NULL};

int main(void)
{
    struct Screen *priv;
    BPTR con;
    int i;

    if (!open_intuition())
        return 20;
    pub = OpenScreenTags(NULL, SA_PubName, (ULONG)"S23PUB", SA_DisplayID, 0x29004, SA_Width, 640, SA_Height, 512,
                         SA_Depth, 1, SA_Behind, TRUE, SA_Title, (ULONG)"pub", TAG_DONE);
    if (!pub)
        return 20;
    PubScreenStatus(pub, 0);
    for (i = 0; names[i]; i++)
        show_name(names[i], names[i][4] != '1');
    P_BOOL("S23PUB is in front", IntuitionBase->FirstScreen == pub);

    P_SECTION("S23PUB is the default public screen");
    SetDefaultPubScreen((STRPTR)"S23PUB");
    for (i = 0; defaults[i]; i++)
        show_name(defaults[i], FALSE);
    SetDefaultPubScreen(NULL);

    P_SECTION("the Workbench in front");
    show_name(T "SCREEN*", FALSE);
    P_SECTION("S23PUB in front");
    ScreenToFront(pub);
    show_name(T "SCREEN*", FALSE);
    show_name(T "SCREEN *", FALSE);
    P_SECTION("a screen that is not public in front of S23PUB");
    priv = OpenScreenTags(NULL, SA_DisplayID, 0x29000, SA_Depth, 1, SA_Title, (ULONG)"private", TAG_DONE);
    show_name(T "SCREEN*", FALSE);
    if (priv)
        CloseScreen(priv);

    P_SECTION("a window that waits for the user");
    note_windows();
    con = Open((STRPTR)T "WAIT/SCREENS23PUB", MODE_NEWFILE);
    Close(con);
    P_BOOL("CloseScreen()", CloseScreen(pub));
    if (new_window()) {
        ActivateWindow(new_window());
        Delay(3);
        key(KEY_BACKSLASH, IEQUALIFIER_CONTROL);
    }
    P_BOOL("CloseScreen() after it", CloseScreen(pub));
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
