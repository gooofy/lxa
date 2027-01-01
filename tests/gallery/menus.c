/*
 * GalleryMenus - menus with checkmarks, sub-items, COMMSEQ, bars and
 * ghosted items/menus (Phase 223).
 *
 * Runs on its own Workbench-like screen so the full-screen menu snapshots
 * are not disturbed by Workbench icons.  The scenario opens every menu
 * (`menus` step) and snapshots the screen.
 */

#include "gallery.h"

/* A baker's.  A MutualExclude bit is the place of an entry in its list. */
static struct NewMenu newmenu[] = {
    { NM_TITLE, (STRPTR)"Bread",         0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Knead",       (STRPTR)"K", 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Flour",         0, 0, 0, 0 },
    { NM_SUB,   (STRPTR)"Rye",           0, CHECKIT, 6, 0 },
    { NM_SUB,   (STRPTR)"Wheat",         0, CHECKIT | CHECKED, 5, 0 },
    { NM_SUB,   (STRPTR)"Oats and Barley", 0, CHECKIT, 3, 0 },
    { NM_ITEM,  NM_BARLABEL,             0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Bake for...",   0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Weigh",       (STRPTR)"W", 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Slice",         0, 0, 0, 0 },
    { NM_ITEM,  NM_BARLABEL,             0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Give Away",   (STRPTR)"G", 0, 0, 0 },
    { NM_TITLE, (STRPTR)"Oven Temperature", 0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Off",           0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Hotter by twenty degrees", (STRPTR)"H", 0, 0, 0 },
    { NM_TITLE, (STRPTR)"Extras",        0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Nuts",        (STRPTR)"N", NM_ITEMDISABLED, 0, 0 },
    { NM_ITEM,  (STRPTR)"Small",         0, CHECKIT | CHECKED, 12, 0 },
    { NM_ITEM,  (STRPTR)"Medium",        0, CHECKIT, 10, 0 },
    { NM_ITEM,  (STRPTR)"Large",         0, CHECKIT, 6, 0 },
    { NM_ITEM,  (STRPTR)"Raisins",     (STRPTR)"R", 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Poppy Seeds", (STRPTR)"P", NM_ITEMDISABLED, 0, 0 },
    { NM_ITEM,  NM_BARLABEL,             0, 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Crust",         0, CHECKIT | MENUTOGGLE | CHECKED, 0, 0 },
    { NM_TITLE, (STRPTR)"Closed",        0, NM_MENUDISABLED, 0, 0 },
    { NM_ITEM,  (STRPTR)"Tomorrow",    (STRPTR)"T", 0, 0, 0 },
    { NM_ITEM,  (STRPTR)"Come back",     0, 0, 0, 0 },
    { NM_END,   NULL,                    0, 0, 0, 0 }
};

static UWORD pens[] = { (UWORD)~0 };

int main(int argc, char **argv)
{
    BOOL newlook = !(argc > 1 && !strcmp(argv[1], "old"));
    struct TextAttr ta11 = { (STRPTR)"topaz.font", 11, 0, 0 };
    struct TextAttr ta9 = { (STRPTR)"topaz.font", 9, 0, 0 };
    struct TextFont *font = NULL;
    BOOL big = argc > 1 && !strcmp(argv[1], "topaz11");
    BOOL nine = argc > 1 && !strcmp(argv[1], "topaz9");         /* in the ROM */
    struct Screen *scr;
    struct Window *win;
    struct Menu *menu;
    APTR vi;

    if (!gallery_open_libs())
        return 20;
    if (big && (!DiskfontBase || !(font = OpenDiskFont(&ta11))))
    {
        printf("GalleryMenus: no topaz 11\n");
        return 10;
    }

    scr = OpenScreenTags(NULL,
        big || nine ? SA_Font : TAG_IGNORE, (ULONG)(nine ? &ta9 : &ta11),
        SA_LikeWorkbench, TRUE,
        SA_Pens, (ULONG)pens,
        SA_Title, (ULONG)"Gallery Menu Screen",
        SA_Depth, 2,
        TAG_END);
    if (!scr)
    {
        printf("GalleryMenus: cannot open screen\n");
        return 10;
    }
    vi = GetVisualInfo(scr, TAG_END);
    menu = CreateMenus(newmenu, TAG_END);
    if (!menu || !LayoutMenus(menu, vi, GTMN_NewLookMenus, newlook, TAG_END))
    {
        printf("GalleryMenus: cannot create menus\n");
        return 10;
    }
    win = OpenWindowTags(NULL,
        WA_Left, 100, WA_Top, 60, WA_Width, 300, WA_Height, 80,
        WA_Title, (ULONG)"Menu Gallery",
        WA_CustomScreen, (ULONG)scr,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Activate, TRUE,
        WA_NewLookMenus, newlook,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MENUPICK | IDCMP_REFRESHWINDOW,
        TAG_END);
    if (!win)
        return 10;
    SetMenuStrip(win, menu);
    gallery_add_window(win);

    gallery_wait();

    ClearMenuStrip(win);
    gallery_close_windows();
    FreeMenus(menu);
    FreeVisualInfo(vi);
    CloseScreen(scr);
    if (font)
        CloseFont(font);
    gallery_close_libs();
    return 0;
}
