/*
 * SimpleMenu: a menu of fixed sizes, made of Intuition's structures; its last item ends the program.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;

#define LINE  12        /* topaz 8 with two pixels above and below */
#define WIDTH 84

enum { WEIGH, MEASURE, UNITS, LEAVE, ITEMS };

static struct IntuiText g_item_texts[ITEMS] = {
    { .IText = (UBYTE *)"Weigh" }, { .IText = (UBYTE *)"Measure" }, { .IText = (UBYTE *)"Units   \273" },
    { .IText = (UBYTE *)"Leave" }
};
static struct IntuiText g_unit_texts[] = { { .IText = (UBYTE *)"Metric" }, { .IText = (UBYTE *)"Imperial" } };

static struct MenuItem g_items[ITEMS], g_units[2];
static struct Menu g_menu = {
    .LeftEdge = 6, .Width = 56, .Height = LINE, .Flags = MENUENABLED, .MenuName = (BYTE *)"Tools", .FirstItem = g_items
};

static void stack_items(struct MenuItem *item, struct IntuiText *text, int count, WORD left, WORD top)
{
    for (; count--; item++, text++, top += LINE)
    {
        text->LeftEdge = 6;         /* pen 0 on the menu's pen 1 */
        text->TopEdge = 2;
        item->LeftEdge = left;
        item->TopEdge = top;
        item->Width = WIDTH;
        item->Height = LINE;
        item->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
        item->ItemFill = text;
        item->NextItem = count ? item + 1 : NULL;
    }
}

/* all items picked in one go; whether "Leave" was one of them */
static BOOL print_picks(UWORD code)
{
    BOOL leave = FALSE;

    for (; code != MENUNULL; code = ItemAddress(&g_menu, code)->NextSelect)
    {
        printf("picked item %ld, sub-item %ld\n", (long)ITEMNUM(code), (long)SUBNUM(code));
        leave |= ITEMNUM(code) == LEAVE;
    }
    return leave;
}

int main(void)
{
    struct Window *win;
    struct IntuiMessage *msg;
    BOOL leave = FALSE;
    int rc = 20;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    stack_items(g_items, g_item_texts, ITEMS, 0, 0);
    stack_items(g_units, g_unit_texts, 2, WIDTH - 10, 3);
    g_items[UNITS].SubItem = g_units;
    win = OpenWindowTags(NULL,
                         WA_Left, 48, WA_Top, 36, WA_Width, 320, WA_Height, 90,
                         WA_Title, (ULONG)"Made by Hand",
                         WA_Activate, TRUE, WA_CloseGadget, TRUE, WA_DragBar, TRUE,
                         WA_IDCMP, IDCMP_MENUPICK | IDCMP_CLOSEWINDOW,
                         TAG_END);
    if (win && SetMenuStrip(win, &g_menu))
    {
        while (!leave)
        {
            WaitPort(win->UserPort);
            msg = (struct IntuiMessage *)GetMsg(win->UserPort);
            leave = msg->Class == IDCMP_CLOSEWINDOW || print_picks(msg->Code);
            ReplyMsg((struct Message *)msg);
        }
        ClearMenuStrip(win);
        rc = 0;
    }
    if (win)
        CloseWindow(win);
    CloseLibrary(IntuitionBase);
    return rc;
}
