/*
 * GadToolsMenu: menus that gadtools.library makes and lays out, with lines, keys and a sub-menu.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>

#include <clib/exec_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *GadToolsBase, *IntuitionBase;

#define ENTRY(type, text, key) { type, (STRPTR)(text), (STRPTR)(key), 0, 0, NULL }
#define LINE { NM_ITEM, NM_BARLABEL, NULL, 0, 0, NULL }

static struct NewMenu g_menus[] = {
    ENTRY(NM_TITLE, "Map", 0),
    ENTRY(NM_ITEM, "Load...", "L"),
    ENTRY(NM_ITEM, "Keep", "K"),
    LINE,
    ENTRY(NM_ITEM, "Turn", 0),
    ENTRY(NM_SUB, "Left", 0),
    ENTRY(NM_SUB, "Right", 0),
    ENTRY(NM_SUB, "Around", 0),
    LINE,
    { NM_ITEM, (STRPTR)"Put Away...", (STRPTR)"P", 0, 0, (APTR)TRUE },     /* ends the program */
    ENTRY(NM_TITLE, "Mark", 0),
    ENTRY(NM_ITEM, "Everything", "E"),
    LINE,
    ENTRY(NM_ITEM, "Inverse", "I"),
    ENTRY(NM_ITEM, "Nothing", 0),
    ENTRY(NM_END, 0, 0)
};

static void watch(struct Window *win, struct Menu *menus)
{
    struct IntuiMessage *msg;
    BOOL end = FALSE;
    UWORD code;

    while (!end)
    {
        WaitPort(win->UserPort);
        msg = (struct IntuiMessage *)GetMsg(win->UserPort);
        end = msg->Class == IDCMP_CLOSEWINDOW;
        code = msg->Class == IDCMP_MENUPICK ? msg->Code : MENUNULL;
        while (code != MENUNULL)
        {
            struct MenuItem *item = ItemAddress(menus, code);

            printf("picked menu %ld, item %ld, sub-item %ld\n", (long)MENUNUM(code), (long)ITEMNUM(code), (long)SUBNUM(code));
            end |= GTMENUITEM_USERDATA(item) != NULL;
            code = item->NextSelect;
        }
        ReplyMsg((struct Message *)msg);
    }
}

int main(void)
{
    struct Screen *scr = NULL;
    struct Window *win = NULL;
    struct Menu *menus = NULL;
    APTR visual = NULL;
    int rc = 20;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (IntuitionBase && GadToolsBase)
        scr = LockPubScreen(NULL);      /* until the visual info is gone: that belongs to it */
    if (scr)
        win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)scr, WA_Width, 380, WA_Height, 90,
                             WA_CloseGadget, TRUE, WA_Activate, TRUE,
                             WA_Title, (ULONG)"Made by GadTools", WA_IDCMP, IDCMP_MENUPICK | IDCMP_CLOSEWINDOW, TAG_END);
    if (win)
    {
        visual = GetVisualInfo(scr, TAG_END);
        menus = CreateMenus(g_menus, TAG_END);
        if (visual && menus && LayoutMenus(menus, visual, TAG_END) && SetMenuStrip(win, menus))
        {
            watch(win, menus);
            ClearMenuStrip(win);
            rc = 0;
        }
        CloseWindow(win);
        FreeMenus(menus);
        FreeVisualInfo(visual);
    }
    if (scr)
        UnlockPubScreen(NULL, scr);
    if (GadToolsBase)
        CloseLibrary(GadToolsBase);
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    return rc;
}
