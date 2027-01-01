/*
 * MenuLayout: the program itself works out the places of its menus from the screen's font.
 *
 * With key equivalents, check marks that exclude each other, a disabled item and a sub-menu.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;

enum { TITLE, ITEM, SUB };

/* In the order of the menus: a title, its items, and behind an item what its sub-menu has. */
static const struct
{
    UBYTE level;
    BYTE  key;
    UWORD flags;
    LONG  exclude;      /* bit n: the nth item of this menu */
    char *text;
} g_plan[] = {
    { TITLE, 0,   MENUENABLED, 0, "Game" },
    { ITEM,  'S', ITEMENABLED, 0, "Store" },
    { ITEM,  0,   ITEMENABLED, 0, "Strength \273" },
    { SUB,   0,   ITEMENABLED, 0, "Beginner" },
    { SUB,   0,   ITEMENABLED, 0, "Club" },
    { SUB,   0,   ITEMENABLED, 0, "Master" },
    { ITEM,  'O', ITEMENABLED, 0, "Old One..." },
    { ITEM,  'Q', ITEMENABLED, 0, "Quit" },
    { TITLE, 0,   MENUENABLED, 0, "Move" },
    { ITEM,  'B', 0,           0, "Take Back" },
    { ITEM,  'H', ITEMENABLED, 0, "Hint" },
    { TITLE, 0,   MENUENABLED, 0, "Board" },
    { ITEM,  0,   ITEMENABLED | CHECKIT, 1 << 1 | 1 << 2, "9 x 9" },
    { ITEM,  0,   ITEMENABLED | CHECKIT, 1 << 0 | 1 << 2, "13 x 13" },
    { ITEM,  0,   ITEMENABLED | CHECKIT | CHECKED, 1 << 0 | 1 << 1, "19 x 19" },
    { ITEM,  'T', ITEMENABLED, 0, "Turn Around" },
};

#define COUNT (sizeof(g_plan) / sizeof(g_plan[0]))

static struct Menu g_titles[COUNT];
static struct MenuItem g_items[COUNT];
static struct IntuiText g_texts[COUNT];

static WORD length(char *text, struct TextAttr *font)
{
    struct IntuiText it = { .ITextFont = font, .IText = (UBYTE *)text };

    return IntuiTextLength(&it);
}

/* Items below each other, all as wide as the widest needs.  Returns that width. */
static WORD place(struct MenuItem *first, WORD left, WORD top)
{
    struct MenuItem *item;
    WORD width = 0, needs;

    for (item = first; item; item = item->NextItem)
    {
        struct IntuiText *text = item->ItemFill;

        needs = text->LeftEdge + IntuiTextLength(text) + 6;
        if (item->Flags & COMMSEQ)
            needs += COMMWIDTH + text->ITextFont->ta_YSize;
        if (needs > width)
            width = needs;
    }
    for (item = first; item; item = item->NextItem)
    {
        item->LeftEdge = left;
        item->TopEdge = top;
        item->Width = width;
        top += item->Height;
        if (item->SubItem)
            place(item->SubItem, width - 12, 2);      /* at the right edge, with the arrow */
    }
    return width;
}

static struct Menu *make_menus(struct TextAttr *font)
{
    struct Menu *menu = NULL;
    struct MenuItem *parent = NULL, **link = NULL;
    WORD left = 4;
    int i;

    for (i = 0; i < COUNT; i++)
    {
        struct MenuItem *item = &g_items[i];

        if (g_plan[i].level == TITLE)
        {
            if (menu)
                menu->NextMenu = &g_titles[i];
            menu = &g_titles[i];
            menu->MenuName = (BYTE *)g_plan[i].text;
            menu->Flags = g_plan[i].flags;
            menu->LeftEdge = left;
            menu->Width = length(g_plan[i].text, font) + 10;
            left += menu->Width + 12;
            link = &menu->FirstItem;
            continue;
        }
        g_texts[i].LeftEdge = g_plan[i].flags & CHECKIT ? CHECKWIDTH : 3;
        g_texts[i].TopEdge = 1;
        g_texts[i].ITextFont = font;
        g_texts[i].IText = (UBYTE *)g_plan[i].text;
        item->ItemFill = &g_texts[i];
        item->Height = font->ta_YSize + 2;
        item->Flags = g_plan[i].flags | ITEMTEXT | HIGHCOMP | (g_plan[i].key ? COMMSEQ : 0);
        item->Command = g_plan[i].key;
        item->MutualExclude = g_plan[i].exclude;
        if (g_plan[i].level == SUB && parent)
        {
            link = &parent->SubItem;
            while (*link)
                link = &(*link)->NextItem;
            *link = item;
            link = &parent->NextItem;       /* for what follows the sub-menu */
        }
        else
        {
            *link = item;
            parent = item;
            link = &item->NextItem;
        }
    }
    for (menu = g_titles; menu; menu = menu->NextMenu)
        place(menu->FirstItem, 0, 0);
    return g_titles;
}

static BOOL picked_quit(struct Menu *menus, UWORD code)
{
    BOOL quit = FALSE;

    while (code != MENUNULL)
    {
        struct MenuItem *item = ItemAddress(menus, code);

        printf("picked %s\n", ((struct IntuiText *)item->ItemFill)->IText);
        quit |= item->Command == 'Q';
        code = item->NextSelect;
    }
    return quit;
}

static void watch(struct Window *win, struct Menu *menus)
{
    struct IntuiMessage *msg;
    BOOL end = FALSE;

    printf("The menus are ready.\n");
    while (!end)
    {
        WaitPort(win->UserPort);
        msg = (struct IntuiMessage *)GetMsg(win->UserPort);
        end = msg->Class == IDCMP_CLOSEWINDOW || (msg->Class == IDCMP_MENUPICK && picked_quit(menus, msg->Code));
        ReplyMsg((struct Message *)msg);
    }
}

/* two lines in the middle of a window that is as large as they need */
static struct Window *open_window(struct Screen *scr, struct DrawInfo *look)
{
    static char *lines[] = { "These menus fit", "the font of the screen" };
    WORD widest = length(lines[1], scr->Font), line = scr->Font->ta_YSize + 2;
    struct Window *win = OpenWindowTags(NULL,
                                        WA_PubScreen, (ULONG)scr,
                                        WA_Left, 24, WA_InnerWidth, widest + 40, WA_InnerHeight, 2 * line + 12,
                                        WA_Title, (ULONG)"Own Layout",
                                        WA_Activate, TRUE, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                                        WA_NoCareRefresh, TRUE,
                                        WA_IDCMP, IDCMP_MENUPICK | IDCMP_CLOSEWINDOW,
                                        TAG_END);
    int i;

    for (i = 0; win && i < 2; i++)
    {
        struct IntuiText text = {
            .FrontPen = look->dri_Pens[i ? HIGHLIGHTTEXTPEN : TEXTPEN], .DrawMode = JAM1,
            .ITextFont = scr->Font, .IText = (UBYTE *)lines[i]
        };

        PrintIText(win->RPort, &text, (win->Width - length(lines[i], scr->Font)) / 2, win->BorderTop + 6 + i * line);
    }
    return win;
}

int main(void)
{
    struct Screen *scr;
    struct DrawInfo *look;
    struct Window *win = NULL;
    int rc = 20;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    scr = LockPubScreen(NULL);
    look = scr ? GetScreenDrawInfo(scr) : NULL;
    if (look)
        win = open_window(scr, look);
    if (win)
    {
        struct Menu *menus = make_menus(scr->Font);

        if (SetMenuStrip(win, menus))
        {
            watch(win, menus);
            ClearMenuStrip(win);
            rc = 0;
        }
        CloseWindow(win);
    }
    if (look)
        FreeScreenDrawInfo(scr, look);
    if (scr)
        UnlockPubScreen(NULL, scr);
    CloseLibrary(IntuitionBase);
    return rc;
}
